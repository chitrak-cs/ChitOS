#include "boot.h"
#include "diag.h"
#include "early.h"
#include "format.h"
#include "log.h"
#include "parse.h"
#include "vm.h"

static struct acpi_info platform;

const struct acpi_info *acpi_platform(void)
{
    return &platform;
}

// Limine protocol 877c2d4, Memory Map Feature. Revision 6 places the RSDP,
// root and child tables only in these three kinds of firmware storage.
// Validate every byte, even when a table spans adjacent or overlapping entries.
static bool firmware_range(uint64_t start, size_t bytes)
{
    if (!bytes || bytes > UINT64_MAX - start)
        return false;
    uint64_t end = start + bytes;
    for (size_t i = 0; i < boot.map.count; ++i) {
        const struct limine_memmap_entry *e = &boot.map.entries[i];
        if (e->base > start)
            break;
        if (e->type != LIMINE_MEMMAP_ACPI_RECLAIMABLE && e->type != LIMINE_MEMMAP_ACPI_NVS &&
            e->type != LIMINE_MEMMAP_RESERVED_MAPPED)
            continue;
        if (e->base + e->length > start)
            start = e->base + e->length;
        if (start >= end)
            return true;
    }
    return false;
}

static void release_mapping(virt_addr base, size_t mapped, size_t pages)
{
    for (size_t i = 0; i < mapped; i++)
        KASSERT(!vm_unmap((virt_addr){base.value + i * PAGE_SIZE}, PAGE_SIZE));
    KASSERT(!vm_release(base, pages));
}

// Firmware tables are read-only, NX and WB, matching any existing HHDM
// alias. Never assume the table is directly mapped or touch device registers.
static const uint8_t *map_table(phys_addr pa, size_t bytes)
{
    if (bytes > SDT_LIMIT || !firmware_range(pa.value, bytes))
        return NULL;
    size_t offset = pa.value % PAGE_SIZE;
    size_t pages = (offset + bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    virt_addr base;
    if (vm_reserve(pages, PAGE_SIZE, &base))
        return NULL;
    for (size_t i = 0; i < pages; i++) {
        phys_addr frame = {pa.value - offset + i * PAGE_SIZE};
        if (vm_map((virt_addr){base.value + i * PAGE_SIZE}, frame, PAGE_SIZE, VM_READ | VM_WB)) {
            release_mapping(base, i, pages);
            return NULL;
        }
    }
    return (const uint8_t *)(base.value + offset);
}

static void unmap_table(const uint8_t *data, size_t bytes)
{
    uintptr_t va = (uintptr_t)data;
    size_t offset = va % PAGE_SIZE;
    size_t pages = (offset + bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    release_mapping((virt_addr){va - offset}, pages, pages);
}

static void report(void)
{
    const struct acpi_madt *m = &platform.madt;
    const struct acpi_fadt *f = &platform.fadt;
    char line[192];
    ksnprintf(line, sizeof(line),
              "ACPI revision=%u root=%s tables=%zu lapic=0x%lx records=%zu enabled=%zu ioapics=%zu "
              "overrides=%zu nmi=%zu local_nmi=%zu\r\n",
              (unsigned)platform.revision, platform.revision >= 2 ? "XSDT" : "RSDT", platform.count,
              m->lapic, m->cpu_count, m->enabled, m->io_count, m->override_count, m->nmi_count,
              m->local_count);
    serial_write(line);
    for (size_t i = 0; i < m->cpu_count; i++) {
        const struct acpi_cpu *cpu = &m->cpus[i];
        ksnprintf(line, sizeof(line), "ACPI cpu uid=%u apic=%u enabled=%u x2=%d\r\n", cpu->uid,
                  cpu->id, cpu->flags & 1, cpu->x2);
        serial_write(line);
    }
    for (size_t i = 0; i < m->io_count; ++i) {
        const struct acpi_ioapic *io = &m->io[i];
        ksnprintf(line, sizeof(line), "ACPI ioapic id=%u address=0x%x gsi_base=%u\r\n",
                  (unsigned)io->id, io->address, io->gsi_base);
        serial_write(line);
    }
    for (size_t i = 0; i < m->override_count; ++i) {
        const struct acpi_override *o = &m->overrides[i];
        ksnprintf(line, sizeof(line), "ACPI override bus=%u irq=%u gsi=%u flags=0x%x\r\n",
                  (unsigned)o->bus, (unsigned)o->irq, o->gsi, (unsigned)o->flags);
        serial_write(line);
    }
    ksnprintf(line, sizeof(line),
              "ACPI FADT sci=%u century=0x%x pm_timer=0x%lx bits=%u reset=0x%lx value=0x%x\r\n",
              (unsigned)f->sci, (unsigned)f->century, f->timer.address, (unsigned)f->timer_bits,
              f->reset.address, (unsigned)f->reset_value);
    serial_write(line);
    ksnprintf(line, sizeof(line),
              "ACPI HPET base=0x%lx id=0x%x minimum_tick=%u MCFG windows=%zu\r\n",
              platform.hpet.base.address, platform.hpet.id, (unsigned)platform.hpet.minimum_tick,
              platform.window_count);
    serial_write(line);
    for (size_t i = 0; i < platform.window_count; ++i) {
        const struct acpi_ecam *w = &platform.windows[i];
        ksnprintf(line, sizeof(line), "ACPI ECAM base=0x%lx segment=%u buses=%u-%u\r\n", w->base,
                  (unsigned)w->segment, (unsigned)w->first, (unsigned)w->last);
        serial_write(line);
    }
    kprintf("ACPI %s / CPUs=%zu IOAPIC=%zu HPET=%d MCFG=%zu\r\n",
            platform.revision >= 2 ? "XSDT" : "RSDT", m->enabled, m->io_count,
            platform.hpet.base.address != 0, platform.window_count);
}

void acpi_init(void)
{
    const struct acpi_source source = {map_table, unmap_table};
    if (!boot.has_rsdp)
        panic("ACPI RSDP missing");
    if (!acpi_discover(&platform, &source, boot.rsdp))
        panic("ACPI invalid or inaccessible tables");
    report();
    kprintf("CHITOS-M7-ACPI-OK\r\n");
}
