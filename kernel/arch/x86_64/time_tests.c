#include "apic.h"
#include "diag.h"
#include "early.h"
#include "ktime.h"
#include "log.h"

static void mask_timer(bool masked)
{
    bool enabled = irq_save();
    lapic_timer_mask(masked);
    irq_restore(enabled);
}

KTEST(time_ticks, "time", false)
{
    irq_restore(true);
    uint64_t start = monotonic_ns();
    uint64_t before = timer_ticks();
    KASSERT(delay_ns(NS_PER_SEC));
    uint64_t elapsed = monotonic_ns() - start;
    uint64_t ticks = timer_ticks() - before;
    mask_timer(true);
    // Allow any vector already pending in the LAPIC to retire.
    KASSERT(delay_ns(3 * NS_PER_MS));
    uint64_t stopped = timer_ticks();
    uint64_t test = monotonic_ns();
    KASSERT(delay_ns(30 * NS_PER_MS) && monotonic_ns() - test >= 30 * NS_PER_MS);
    uint64_t masked = timer_ticks() - stopped;
    mask_timer(false);
    KASSERT(delay_ns(50 * NS_PER_MS));
    uint64_t resumed = timer_ticks() - stopped;
    log_message(INFO, "timer", "elapsed_ns=%lu ticks=%lu masked=%lu resumed=%lu", elapsed, ticks,
                masked, resumed);
    KASSERT(elapsed >= NS_PER_SEC && elapsed <= 1100 * NS_PER_MS);
    KASSERT(ticks >= 700 && ticks <= 1300 && masked == 0 && resumed > 0);
    KASSERT(interrupts_enabled());
}

struct callback_test {
    struct timer_event first, second, cancelled;
    unsigned sequence;
    volatile unsigned completed;
    uint64_t deadline;
};

static void record(void *arg)
{
    struct callback_test *test = arg;
    KASSERT(!interrupts_enabled() && lapic_in_service(LAPIC_TIMER));
    KASSERT(monotonic_ns() >= test->deadline);
    if (test->sequence == 0) {
        test->sequence = 1;
        KASSERT(!timer_arm(&test->first, monotonic_ns() + 2 * NS_PER_MS, record, test));
    } else {
        KASSERT(test->sequence == 12);
        test->sequence = 121;
        test->completed = 1;
    }
}

static void second(void *arg)
{
    struct callback_test *test = arg;
    KASSERT(test->sequence == 1 && !interrupts_enabled());
    test->sequence = 12;
}

KTEST(time_callbacks, "time", false)
{
    struct callback_test test = {0};
    const struct wall_time *utc = boot_utc();
    KASSERT(utc->month && utc->month <= 12 && utc->hour < 24);
    uint64_t ms = uptime_ms();
    KASSERT(delay_ns(0) && !delay_ns(UINT64_MAX));
    test.deadline = monotonic_ns() + 5 * NS_PER_MS;
    KASSERT(!timer_arm(&test.first, test.deadline, record, &test));
    KASSERT(timer_arm(&test.first, test.deadline, record, &test) == -16);
    KASSERT(!timer_arm(&test.second, test.deadline, second, &test));
    KASSERT(!timer_arm(&test.cancelled, 0, second, &test));
    KASSERT(timer_cancel(&test.cancelled) && !timer_cancel(&test.cancelled));
    KASSERT(!interrupts_enabled());
    irq_restore(true);
    for (unsigned i = 0; i < 100 && !test.completed; ++i)
        KASSERT(delay_ns(NS_PER_MS));
    disable_interrupts();
    KASSERT(test.completed && test.sequence == 121 && uptime_ms() >= ms + 7);
    KASSERT(!timer_cancel(&test.first) && !timer_cancel(&test.second));
    kprintf("TIME callbacks FIFO=121 cancelled=1 rearmed=1 IF=0\r\n");
}
