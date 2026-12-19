#include "irq.h"
#include "apic.h"
#include "boot.h"
#include "cpu.h"
#include "diag.h"
#include "early.h"
#include "format.h"
#include "interrupt.h"
#include "io.h"
#include "log.h"
#include "vm.h"

// Single BSP with IF clear protects the selector/window pair, redirection
// entries, handler lifetimes and counters. No nested maskable interrupts.
static virt_addr controllers[16];
static struct irq_layout layout;
static struct line {
    irq_handler handler;
    void *context;
    struct irq_stats stats;
} lines[IRQ_LIMIT - IRQ_FIRST];
static struct irq_totals totals;
static bool dispatching;

static void park_pic(void)
{
    // 8259A ICW1-4. Cascaded, IRQ2 connects the slave, 8086 mode.
    out8(0x20, 0x11);
    out8(0xa0, 0x11);
    out8(0x21, 0x20);
    out8(0xa1, 0x28);
    out8(0x21, 4);
    out8(0xa1, 2);
    out8(0x21, 1);
    out8(0xa1, 1);
    out8(0x21, 0xff);
    out8(0xa1, 0xff);
    KASSERT(in8(0x21) == 0xff && in8(0xa1) == 0xff);
}

// 82093AA §§3.1-3.2. Select a register then access its 32-bit data window.
static uint32_t io_read(unsigned id, unsigned reg)
{
    uintptr_t base = controllers[id].value;
    mmio_write32(base, reg);
    return mmio_read32(base + 0x10);
}

static void io_write(unsigned id, unsigned reg, uint32_t value)
{
    uintptr_t base = controllers[id].value;
    mmio_write32(base, reg);
    mmio_write32(base + 0x10, value);
}

static void set_mask(size_t index, bool masked)
{
    const struct irq_pin *p = &layout.pins[index];
    unsigned reg = 0x10 + 2 * p->pin;
    struct irq_stats *s = &lines[index].stats;
    uint32_t value = s->vector | p->mode | (masked ? APIC_MASK : 0);
    io_write(p->controller, reg, value);
    // Drain posted writes and compare writable fields only (exclude delivery
    // status and remote IRR). Fixed delivery, physical destination.
    KASSERT((io_read(p->controller, reg) & 0x1afff) == value);
    s->masked = masked;
}

static void dispatch(const struct interrupt_frame *frame)
{
    if (frame->vector == LAPIC_SPURIOUS) {
        totals.spurious++;
        return;
    }
    if (frame->vector == LAPIC_ERROR) {
        totals.last_error = lapic_error();
        totals.errors++;
    } else {
        struct line *line = &lines[frame->vector - IRQ_FIRST];
        if (line->handler && !line->stats.masked) {
            dispatching = true;
            line->stats.calls++;
            line->handler(line->context);
            dispatching = false;
        } else {
            line->stats.stray++;
        }
    }
    lapic_eoi();
    totals.eois++;
}

static void program_pin(size_t i, uint32_t destination)
{
    const struct irq_pin *p = &layout.pins[i];
    unsigned reg = 0x10 + 2 * p->pin;
    uint8_t vector = IRQ_FIRST + i;
    lines[i].stats = (struct irq_stats){.gsi = p->gsi,
                                        .vector = vector,
                                        .active_low = p->mode & APIC_LOW,
                                        .level = p->mode & APIC_LEVEL};
    interrupt_set_handler(vector, dispatch);
    // Mask before changing either half, then install the destination first.
    io_write(p->controller, reg, io_read(p->controller, reg) | APIC_MASK);
    io_write(p->controller, reg + 1, destination << 24);
    KASSERT((io_read(p->controller, reg + 1) >> 24) == destination);
    set_mask(i, true);
}

void irq_init(void)
{
    KASSERT(!interrupts_enabled() && !layout.count);
    const struct acpi_madt *m = &acpi_platform()->madt;
    park_pic();
    interrupt_set_handler(LAPIC_SPURIOUS, dispatch);
    interrupt_set_handler(LAPIC_ERROR, dispatch);
    uint32_t id = lapic_start(m->lapic);
    // Without interrupt remapping the destination is eight bits, 255 broadcasts.
    KASSERT(id < 255 && id == boot.bsp_lapic_id);
    unsigned counts[16];
    char report[128];
    for (size_t i = 0; i < m->io_count; ++i) {
        const struct acpi_ioapic *io = &m->io[i];
        KASSERT(io->address && !(io->address % PAGE_SIZE) && io->address != m->lapic);
        for (size_t j = 0; j < i; ++j)
            KASSERT(io->address != m->io[j].address);
        KASSERT(!map_mmio((phys_addr){io->address}, PAGE_SIZE, &controllers[i]));
        uint32_t version = io_read(i, 1);
        KASSERT((version & 255) >= 0x10 && (version & 255) != 0xff);
        counts[i] = 1 + ((version >> 16) & 255);
        ksnprintf(report, sizeof(report), "IRQ ioapic=%zu version=0x%x base=%u pins=%u\r\n", i,
                  version & 255, io->gsi_base, counts[i]);
        serial_write(report);
    }
    KASSERT(irq_routes(&layout, m, counts));
    for (size_t i = 0; i < layout.count; i++)
        program_pin(i, id);
    irq_restore(true);
    KASSERT(interrupts_enabled());
    ksnprintf(report, sizeof(report),
              "IRQ pic=0x20/0x28 mask=0xffff mode=%s id=%u masked=%zu IF=1\r\n",
              boot_cpu.x2apic ? "x2apic" : "xapic", id, layout.count);
    serial_write(report);
    kprintf("CHITOS-M8-IRQ-OK  /  APIC=%u pins=%zu masked IF=1\r\n", id, layout.count);
}

static int resolve(struct irq_source source)
{
    uint32_t gsi = source.number;
    if (source.isa) {
        if (gsi >= 16)
            return -IRQ_EINVAL;
        if (!layout.valid[gsi])
            return -IRQ_ENOENT;
        gsi = layout.isa[gsi];
    }
    int i = irq_index(&layout, gsi);
    return i < 0 || layout.pins[i].reserved ? -IRQ_ENOENT : i;
}

int irq_request(struct irq_source source, irq_handler handler, unsigned flags, const char *name,
                void *context)
{
    if (!handler || !name || !*name || (flags & ~IRQ_START_MASKED))
        return -IRQ_EINVAL;
    int i = resolve(source);
    if (i < 0)
        return i;
    bool enabled = irq_save();
    struct line *line = &lines[i];
    int rc = -IRQ_EBUSY;
    if (!dispatching && !line->handler && !lapic_pending(line->stats.vector)) {
        line->handler = handler;
        line->context = context;
        line->stats.name = name;
        if (!(flags & IRQ_START_MASKED))
            set_mask(i, false);
        rc = 0;
    }
    irq_restore(enabled);
    return rc;
}

int irq_free(struct irq_source source, void *context)
{
    int i = resolve(source);
    if (i < 0)
        return i;
    bool enabled = irq_save();
    struct line *line = &lines[i];
    int rc = -IRQ_ENOENT;
    if (line->handler && line->context == context) {
        rc = -IRQ_EBUSY;
        if (!dispatching) {
            set_mask(i, true);
            if (!lapic_pending(line->stats.vector) && !lapic_in_service(line->stats.vector)) {
                line->handler = NULL;
                line->context = NULL;
                line->stats.name = NULL;
                rc = 0;
            }
        }
    }
    irq_restore(enabled);
    return rc;
}

static int change_mask(struct irq_source source, bool masked)
{
    int i = resolve(source);
    if (i < 0)
        return i;
    bool enabled = irq_save();
    bool owned = lines[i].handler != NULL;
    if (owned)
        set_mask(i, masked);
    irq_restore(enabled);
    return owned ? 0 : -IRQ_ENOENT;
}

int irq_mask(struct irq_source source)
{
    return change_mask(source, true);
}

int irq_unmask(struct irq_source source)
{
    return change_mask(source, false);
}

bool irq_at(size_t index, struct irq_stats *out)
{
    if (index >= layout.count || !out)
        return false;
    bool enabled = irq_save();
    *out = lines[index].stats;
    irq_restore(enabled);
    return true;
}

int irq_query(struct irq_source source, struct irq_stats *out)
{
    if (!out)
        return -IRQ_EINVAL;
    int i = resolve(source);
    if (i < 0)
        return i;
    KASSERT(irq_at(i, out));
    return 0;
}

struct irq_totals irq_totals(void)
{
    bool enabled = irq_save();
    struct irq_totals snapshot = totals;
    irq_restore(enabled);
    return snapshot;
}
