#include "apic.h"
#include "clock.h"
#include "cpu.h"
#include "diag.h"
#include "early.h"
#include "format.h"
#include "interrupt.h"
#include "io.h"
#include "log.h"
#include "vm.h"

// The bootstrap CPU owns all counters, the CMOS selector and PIT channel 2.
// Local interrupt exclusion serializes counter extension and calibration.
static struct clocksource source;
static struct wall_time utc;
static virt_addr hpet;
static bool wide;
enum { TICK_HZ = 1000, POLL_LIMIT = 1000000 };

static uint64_t hpet_read(void)
{
    if (!wide)
        return mmio_read32(hpet.value + 0xf0);
    for (unsigned i = 0; i < 8; ++i) {
        uint32_t high = mmio_read32(hpet.value + 0xf4);
        uint32_t low = mmio_read32(hpet.value + 0xf0);
        if (high == mmio_read32(hpet.value + 0xf4))
            return ((uint64_t)high << 32) | low;
    }
    panic("unstable HPET counter");
}

// IA-PC HPET 1.0a §2.3. Take ownership of the main counter only.
// Disable comparator IRQs and legacy replacement before enabling the block.
static void hpet_start(uint64_t address)
{
    KASSERT(!(address & 0x3ff) && !map_mmio((phys_addr){address}, 1024, &hpet));
    uint32_t caps = mmio_read32(hpet.value);
    uint32_t period = mmio_read32(hpet.value + 4);
    KASSERT((caps & 255) && period && period <= 100000000);
    wide = caps & (1u << 13);
    unsigned comparators = 1 + ((caps >> 8) & 31);
    KASSERT(comparators <= 24);
    uint32_t config = mmio_read32(hpet.value + 0x10) & ~3u;
    mmio_write32(hpet.value + 0x10, config);
    for (unsigned i = 0; i < comparators; ++i) {
        uintptr_t reg = hpet.value + 0x100 + i * 0x20;
        mmio_write32(reg, mmio_read32(reg) & ~4u);
    }
    mmio_write32(hpet.value + 0x10, config | 1);
    KASSERT((mmio_read32(hpet.value + 0x10) & 3) == 1);
    source = (struct clocksource){.name = "HPET",
                                  .read = hpet_read,
                                  .mask = wide ? UINT64_MAX : UINT32_MAX,
                                  .numerator = period,
                                  .denominator = 1000000,
                                  .last = hpet_read()};
}

static uint64_t pit_read(void)
{
    out8(0x43, 0x80); // Latch counter 2, then read low and high bytes in order.
    uint16_t count = in8(0x42);
    count |= (uint16_t)in8(0x42) << 8;
    return (uint16_t)(0u - count);
}

static void pit_start(void)
{
    // 8254 mode 2. Gate low during programming, speaker disconnected.
    uint8_t control = in8(0x61) & ~3u;
    out8(0x61, control);
    out8(0x43, 0xb4);
    out8(0x42, 0);
    out8(0x42, 0); // Binary reload 65536.
    out8(0x61, control | 1);
    source = (struct clocksource){.name = "PIT",
                                  .read = pit_read,
                                  .mask = UINT16_MAX,
                                  .numerator = NS_PER_SEC,
                                  .denominator = 1193182,
                                  .last = pit_read()};
}

static uint64_t tsc_read(void)
{
    uint32_t low, high;
    // Order RDTSC after earlier loads and before subsequent instructions.
    __asm__ volatile("lfence; rdtsc; lfence" : "=a"(low), "=d"(high) : : "memory");
    return ((uint64_t)high << 32) | low;
}

static uint8_t cmos_read(uint8_t index)
{
    // PC RTC index bit 7 stays clear so NMI delivery stays enabled.
    out8(0x70, index);
    return in8(0x71);
}

const struct wall_time *boot_utc(void)
{
    return &utc;
}

uint64_t monotonic_ns(void)
{
    bool enabled = irq_save();
    uint64_t now = clock_sample(&source);
    irq_restore(enabled);
    return now;
}

uint64_t uptime_ms(void)
{
    return monotonic_ns() / NS_PER_MS;
}

bool delay_ns(uint64_t duration)
{
    uint64_t start = monotonic_ns(), previous = start;
    if (duration > UINT64_MAX - start)
        return false;
    unsigned budget = POLL_LIMIT;
    while (previous - start < duration) {
        uint64_t now = monotonic_ns();
        if (now != previous)
            budget = POLL_LIMIT;
        else if (!--budget)
            return false;
        previous = now;
        __asm__ volatile("pause");
    }
    return true;
}

static uint64_t median(uint64_t a, uint64_t b, uint64_t c)
{
    if (a > b) {
        uint64_t tmp = a;
        a = b;
        b = tmp;
    }
    return c < a ? a : c > b ? b : c;
}

// Compare both counters to the independent reference over three windows.
// Normalize by actual elapsed time so an overshoot is not counted as drift.
static uint32_t calibrate(uint64_t *tsc_hz)
{
    uint64_t reload[3], rates[3] = {0};
    for (unsigned i = 0; i < 3; ++i) {
        lapic_measure_start();
        uint64_t start = monotonic_ns();
        uint64_t cycles = boot_cpu.tsc ? tsc_read() : 0;
        if (!delay_ns(10 * NS_PER_MS))
            panic("clock source stalled");
        uint64_t elapsed = monotonic_ns() - start;
        if (boot_cpu.tsc)
            cycles = tsc_read() - cycles;
        uint32_t counts = lapic_measure_stop();
        KASSERT(elapsed && counts && counts != UINT32_MAX);
        reload[i] = ((uint64_t)counts * (NS_PER_SEC / TICK_HZ) + elapsed / 2) / elapsed;
        if (cycles <= UINT64_MAX / NS_PER_SEC)
            rates[i] = cycles * NS_PER_SEC / elapsed;
    }
    *tsc_hz = median(rates[0], rates[1], rates[2]);
    uint64_t count = median(reload[0], reload[1], reload[2]);
    KASSERT(count && count <= UINT32_MAX);
    return count;
}

static void tick(const struct interrupt_frame *frame)
{
    KASSERT(frame->vector == LAPIC_TIMER);
    timer_tick();
    lapic_eoi();
}

void time_init(void)
{
    bool enabled = irq_save();
    const struct acpi_info *platform = acpi_platform();
    if (!rtc_read(cmos_read, platform->fadt.century, &utc))
        panic("RTC unstable or invalid");
    if (platform->hpet.base.address)
        hpet_start(platform->hpet.base.address);
    else
        pit_start();
    const char *reference = source.name;
    uint64_t hz;
    uint32_t count = calibrate(&hz);
    clock_prefer_tsc(&source, boot_cpu.tsc && boot_cpu.invariant_tsc, tsc_read, hz);
    interrupt_set_handler(LAPIC_TIMER, tick);
    lapic_periodic(count);
    irq_restore(enabled);
    log_set_clock(uptime_ms);
    char line[140];
    ksnprintf(line, sizeof(line),
              "TIME reference=%s source=%s tsc_hz=%lu lapic_div=16 reload=%u target=%u\r\n",
              reference, source.name, hz, count, TICK_HZ);
    serial_write(line);
    log_message(INFO, "rtc", "%04u-%02u-%02u %02u:%02u:%02u UTC", utc.year, utc.month, utc.day,
                utc.hour, utc.minute, utc.second);
    kprintf("CHITOS-M9-TIME-OK  /  %s + LAPIC %u Hz\r\n", source.name, TICK_HZ);
}
