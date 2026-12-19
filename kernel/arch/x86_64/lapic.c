#include "apic.h"
#include "cpu.h"
#include "diag.h"
#include "io.h"
#include "vm.h"

// Intel SDM Vol. 3A chapter 13. Register numbers are 16-byte MMIO slots
// in xAPIC mode, or offsets from MSR 0x800 in x2APIC mode.
enum {
    BASE_MSR = 0x1b,
    ENABLE = 1 << 11,
    EXTENDED = 1 << 10,
    ID = 0x02,
    VERSION = 0x03,
    TPR = 0x08,
    EOI = 0x0b,
    SVR = 0x0f,
    ISR = 0x10,
    IRR = 0x20,
    ESR = 0x28,
    CMCI = 0x2f,
    TIMER = 0x32,
    THERMAL = 0x33,
    PERFORMANCE = 0x34,
    LINT0 = 0x35,
    LINT1 = 0x36,
    ERROR_LVT = 0x37,
    INITIAL_COUNT = 0x38,
    CURRENT_COUNT = 0x39,
    DIVIDE = 0x3e,
    PERIODIC = 1u << 17
};
static virt_addr mmio;

static uint32_t load(unsigned reg)
{
    if (boot_cpu.x2apic)
        return (uint32_t)read_msr(0x800 + reg);
    return mmio_read32(mmio.value + 16 * reg);
}

static void store(unsigned reg, uint32_t value)
{
    if (boot_cpu.x2apic) {
        // Vol. 3A §13.12.3. Order device acknowledgement before an x2APIC EOI.
        __asm__ volatile("mfence; lfence" ::: "memory");
        write_msr(0x800 + reg, value);
    } else {
        mmio_write32(mmio.value + 16 * reg, value);
    }
}

bool lapic_in_service(uint8_t vector)
{
    return load(ISR + vector / 32) & (1u << (vector % 32));
}

bool lapic_pending(uint8_t vector)
{
    return load(IRR + vector / 32) & (1u << (vector % 32));
}

void lapic_eoi(void)
{
    store(EOI, 0);
}

uint32_t lapic_error(void)
{
    store(ESR, 0);
    return load(ESR);
}

uint32_t lapic_start(uint64_t address)
{
    KASSERT(boot_cpu.apic);
    uint64_t base = read_msr(BASE_MSR);
    KASSERT(address && (base & ~0xfffUL) == address && (base & ENABLE));
    if (boot_cpu.x2apic) {
        if (!(base & EXTENDED))
            write_msr(BASE_MSR, base | EXTENDED);
        KASSERT(read_msr(BASE_MSR) & EXTENDED);
    } else {
        KASSERT(!(base & EXTENDED));
        KASSERT(!map_mmio((phys_addr){address}, PAGE_SIZE, &mmio));
    }
    uint32_t version = load(VERSION);
    unsigned last = (version >> 16) & 255;
    KASSERT((version & 0xf0) == 0x10 && last >= 3 && last <= 6);
    store(ERROR_LVT, APIC_MASK | LAPIC_ERROR);
    store(TIMER, APIC_MASK);
    store(INITIAL_COUNT, 0);
    store(LINT0, APIC_MASK);
    store(LINT1, APIC_MASK);
    if (last >= 4)
        store(PERFORMANCE, APIC_MASK);
    if (last >= 5)
        store(THERMAL, APIC_MASK);
    if (last >= 6)
        store(CMCI, APIC_MASK);
    store(TPR, 0);
    store(SVR, (1u << 8) | LAPIC_SPURIOUS);
    (void)lapic_error();
    store(ERROR_LVT, LAPIC_ERROR);
    KASSERT((load(SVR) & 0x1ff) == 0x1ff && (load(ERROR_LVT) & 0x100ff) == LAPIC_ERROR);
    KASSERT((load(TIMER) & load(LINT0) & load(LINT1) & APIC_MASK) && load(TPR) == 0);
    uint32_t id = load(ID);
    return boot_cpu.x2apic ? id : id >> 24;
}

// Intel SDM Vol. 3A §13.5.4. Use the same /16 divider in both modes.
// Stop a countdown before changing modes. Loading the initial count starts it.
void lapic_measure_start(void)
{
    store(INITIAL_COUNT, 0);
    store(TIMER, APIC_MASK | LAPIC_TIMER);
    store(DIVIDE, 3);
    store(INITIAL_COUNT, UINT32_MAX);
}

uint32_t lapic_measure_stop(void)
{
    uint32_t remaining = load(CURRENT_COUNT);
    store(INITIAL_COUNT, 0);
    return UINT32_MAX - remaining;
}

void lapic_timer_mask(bool masked)
{
    uint32_t value = PERIODIC | LAPIC_TIMER | (masked ? APIC_MASK : 0);
    store(TIMER, value);
    KASSERT((load(TIMER) & 0x700ff) == value);
}

void lapic_periodic(uint32_t count)
{
    KASSERT(count);
    store(INITIAL_COUNT, 0);
    store(DIVIDE, 3);
    lapic_timer_mask(false);
    store(INITIAL_COUNT, count);
}
