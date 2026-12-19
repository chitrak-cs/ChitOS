#pragma once
#include <stdbool.h>
#include <stdint.h>

#define NS_PER_MS 1000000UL
#define NS_PER_SEC 1000000000UL

struct wall_time {
    unsigned year, month, day, hour, minute, second;
};

// Bootstrap CPU only. Monotonic time starts at source initialization.
// The UTC sample is a boot snapshot, never a source for deadlines.
void time_init(void);
uint64_t monotonic_ns(void);
uint64_t uptime_ms(void);
uint64_t timer_ticks(void);
bool delay_ns(uint64_t duration);
const struct wall_time *boot_utc(void);

// Zero-initialize before first use. Caller owns the object through cancellation
// or callback return. No sleeps or blocking in callbacks. A callback can rearm.
struct timer_event {
    uint64_t deadline;
    void (*callback)(void *);
    void *context;
    struct timer_event *next;
};
int timer_arm(struct timer_event *event, uint64_t deadline, void (*callback)(void *),
              void *context);
bool timer_cancel(struct timer_event *event);
