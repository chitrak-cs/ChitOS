#pragma once
#include "ktime.h"

// Serialized by disabling local IRQs, including updates of the fractional carry.
struct clocksource {
    const char *name;
    uint64_t (*read)(void);
    uint64_t mask, numerator, denominator;
    uint64_t last, remainder, ns;
};
uint64_t clock_sample(struct clocksource *source);
bool clock_prefer_tsc(struct clocksource *source, bool invariant, uint64_t (*read)(void),
                      uint64_t hz);
bool rtc_read(uint8_t (*read)(uint8_t), uint8_t century, struct wall_time *out);
void timer_tick(void);
