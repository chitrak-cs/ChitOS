#include "clock.h"

// Split the conversion so an entire uptime is never multiplied by 10^9.
// The supported ratios bound numerator * denominator below UINT64_MAX.
uint64_t clock_sample(struct clocksource *s)
{
    uint64_t raw = s->read();
    uint64_t delta = (raw - s->last) & s->mask;
    s->last = raw;
    uint64_t whole = delta / s->denominator;
    uint64_t partial = (delta % s->denominator) * s->numerator + s->remainder;
    s->remainder = partial % s->denominator;
    uint64_t extra = partial / s->denominator;
    if (extra > UINT64_MAX - s->ns || whole > (UINT64_MAX - s->ns - extra) / s->numerator)
        s->ns = UINT64_MAX;
    else
        s->ns += whole * s->numerator + extra;
    return s->ns;
}

bool clock_prefer_tsc(struct clocksource *source, bool invariant, uint64_t (*read)(void),
                      uint64_t hz)
{
    if (!invariant || !read || hz < 1000000 || hz > 10000000000UL)
        return false;
    uint64_t epoch = clock_sample(source);
    *source = (struct clocksource){.name = "TSC",
                                   .read = read,
                                   .mask = UINT64_MAX,
                                   .numerator = NS_PER_SEC,
                                   .denominator = hz,
                                   .last = read(),
                                   .ns = epoch};
    return true;
}
