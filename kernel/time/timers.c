#include "clock.h"
#include "early.h"
#include <stddef.h>

// One sorted queue, protected by local IF exclusion. Equal deadlines are FIFO.
// Limit IRQ work even if callbacks repeatedly schedule already-due events.
static struct timer_event *head;
static unsigned pending;
static uint64_t ticks;
enum { CAPACITY = 64 };

uint64_t timer_ticks(void)
{
    bool enabled = irq_save();
    uint64_t snapshot = ticks;
    irq_restore(enabled);
    return snapshot;
}

int timer_arm(struct timer_event *event, uint64_t deadline, void (*callback)(void *), void *context)
{
    if (!event || !callback)
        return -22;
    bool enabled = irq_save();
    int result = 0;
    if (event->callback)
        result = -16;
    else if (pending == CAPACITY)
        result = -28;
    else {
        struct timer_event **link = &head;
        while (*link && (*link)->deadline <= deadline)
            link = &(*link)->next;
        *event = (struct timer_event){deadline, callback, context, *link};
        *link = event;
        pending++;
    }
    irq_restore(enabled);
    return result;
}

static void unlink_event(struct timer_event **link)
{
    struct timer_event *event = *link;
    *link = event->next;
    *event = (struct timer_event){0};
    pending--;
}

bool timer_cancel(struct timer_event *event)
{
    if (!event)
        return false;
    bool enabled = irq_save();
    struct timer_event **link = &head;
    while (*link && *link != event)
        link = &(*link)->next;
    bool found = *link != NULL;
    if (found)
        unlink_event(link);
    irq_restore(enabled);
    return found;
}

void timer_tick(void)
{
    ++ticks;
    uint64_t now = monotonic_ns();
    for (unsigned budget = CAPACITY; budget && head && head->deadline <= now; --budget) {
        void (*callback)(void *) = head->callback;
        void *context = head->context;
        unlink_event(&head);
        callback(context);
    }
}
