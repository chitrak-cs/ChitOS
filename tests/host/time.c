#include "clock.h"
#include "early.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Synthetic CMOS. A changing seconds byte forces a second pair of samples.
static uint8_t cmos[128];
static unsigned busy, changed, reads;

static uint8_t read_cmos(uint8_t reg)
{
    ++reads;
    assert(reg < 128 && reg != 0x0c);
    if (reg == 0x0a && busy) {
        --busy;
        return 0x80;
    }
    if (!reg && changed) {
        --changed;
        return 1;
    }
    return cmos[reg];
}

static uint8_t encode(unsigned value, bool binary)
{
    return binary ? value : value / 10 * 16 + value % 10;
}

static void calendar(void)
{
    struct wall_time t;
    for (unsigned mode = 0; mode <= 6; mode += 2) {
        bool binary = mode & 4;
        cmos[0xb] = mode;
        cmos[0] = encode(58, binary);
        cmos[2] = encode(59, binary);
        cmos[7] = encode(29, binary);
        cmos[8] = 2;
        cmos[9] = encode(24, binary);
        cmos[0x32] = encode(20, binary);
        for (unsigned hour = 0; hour < 24; ++hour) {
            unsigned h = (mode & 2) ? hour : (hour + 11) % 12 + 1;
            cmos[4] = encode(h, binary) | (!(mode & 2) && hour >= 12 ? 0x80 : 0);
            assert(rtc_read(read_cmos, 0x32, &t));
            assert(t.year == 2024 && t.month == 2 && t.day == 29);
            assert(t.hour == hour && t.minute == 59 && t.second == 58);
        }
    }
    busy = 2;
    changed = 1;
    assert(rtc_read(read_cmos, 0, &t) && t.year == 2024 && t.second == 58 && !changed && !busy);
    cmos[9] = 0;
    cmos[0x32] = 21;
    assert(!rtc_read(read_cmos, 0x32, &t)); // 2100 has no February 29.
    cmos[7] = 28;
    assert(rtc_read(read_cmos, 0x32, &t) && t.year == 2100);
    assert(!rtc_read(read_cmos, 0x0c, &t) && !rtc_read(read_cmos, 0x80, &t));
    cmos[4] = 24;
    assert(!rtc_read(read_cmos, 0, &t));
    cmos[4] = 0;
    cmos[0xb] = 4;
    assert(!rtc_read(read_cmos, 0, &t));
    cmos[0xb] = 2;
    cmos[7] = 0x1a;
    assert(!rtc_read(read_cmos, 0, &t));
    cmos[0x0a] = 0x80;
    reads = 0;
    assert(!rtc_read(read_cmos, 0, &t) && reads == 100000);
}

static uint64_t raw, cycles;
static uint64_t reference(void)
{
    return raw;
}
static uint64_t tsc(void)
{
    return cycles;
}

static void counters(void)
{
    struct clocksource s = {
        .read = reference, .mask = UINT16_MAX, .numerator = NS_PER_SEC, .denominator = 1193182};
    uint64_t total = 0;
    for (unsigned i = 0; i < 100000; ++i) {
        total += (i * 73u) % 60000;
        raw = (uint16_t)total;
        assert(clock_sample(&s) == total * NS_PER_SEC / 1193182);
    }
    s = (struct clocksource){.read = reference,
                             .mask = UINT32_MAX,
                             .numerator = 10000000,
                             .denominator = 1000000,
                             .last = UINT32_MAX - 4};
    raw = 5;
    assert(clock_sample(&s) == 100);
    assert(!clock_prefer_tsc(&s, false, tsc, 3000000000));
    assert(!clock_prefer_tsc(&s, true, tsc, 0) && s.read == reference);
    cycles = UINT64_MAX - 10;
    assert(clock_prefer_tsc(&s, true, tsc, 3000000000));
    assert(clock_sample(&s) == 100 && !strcmp(s.name, "TSC"));
    for (unsigned i = 1; i <= 300; i++) {
        ++cycles;
        assert(clock_sample(&s) == 100 + i / 3);
    }
    cycles += 3000000000UL * 60 * 60 * 24 * 365;
    assert(clock_sample(&s) == 200 + NS_PER_SEC * 60 * 60 * 24 * 365);
    s.ns = UINT64_MAX - 2;
    cycles += 30;
    assert(clock_sample(&s) == UINT64_MAX);
}

static bool enabled = true;
static uint64_t now;
static unsigned calls;
bool irq_save(void)
{
    bool old = enabled;
    enabled = false;
    return old;
}
void irq_restore(bool old)
{
    assert(!enabled);
    enabled = old;
}
uint64_t monotonic_ns(void)
{
    return now;
}

static void callback(void *arg)
{
    assert(!enabled && (uintptr_t)arg == calls);
    calls++;
}

static void again(void *arg)
{
    calls++;
    assert(!timer_arm(arg, 0, again, arg));
}

static void timers(void)
{
    struct timer_event events[65] = {0};
    assert(timer_arm(NULL, 0, callback, NULL) == -22);
    for (unsigned i = 64; i > 0; --i)
        assert(!timer_arm(&events[i - 1], i, callback, (void *)(uintptr_t)(i - 1)));
    assert(timer_arm(&events[64], 0, callback, NULL) == -28);
    assert(timer_arm(&events[0], 0, callback, NULL) == -16);
    assert(timer_cancel(&events[63]) && !timer_cancel(&events[63]));
    assert(enabled);
    enabled = false;
    for (now = 0; now < 64; ++now) {
        timer_tick();
        assert(calls == now);
    }
    assert(timer_ticks() == 64 && !enabled);
    calls = 0;
    assert(!timer_arm(&events[0], 0, again, &events[0]));
    timer_tick();
    assert(calls == 64 && timer_cancel(&events[0]));
}

int main(void)
{
    calendar();
    counters();
    timers();
    puts("PASS  RTC modes and retries, wrap, fractional carry, TSC selection and timer queue");
}
