#include "early.h"
#include "keys.h"

// Only IRQ handlers produce events. The BSP consumer disables interrupts
// around dequeue, including its empty check before the atomic STI/HLT idle.
static struct keyboard keyboard;
static struct input_event events[256];
static unsigned head, count;
static struct input_stats stats;
static bool lost;

void input_error(void)
{
    stats.lost++;
    lost = true;
    head = count = 0;
}

static void push(struct input_event event)
{
    if (count == 256)
        input_error();
    events[(head + count) % 256] = event;
    ++count;
}

void input_serial(uint8_t byte)
{
    ++stats.serial;
    push((struct input_event){.kind = SERIAL_BYTE, .text = (char)byte});
}

void input_scancode(uint8_t byte)
{
    struct input_event e;
    if (keyboard_decode(&keyboard, byte, &e)) {
        stats.keys++;
        push(e);
    }
}

struct input_stats input_stats(void)
{
    bool enabled = irq_save();
    struct input_stats snapshot = stats;
    irq_restore(enabled);
    return snapshot;
}

struct input_event input_wait(void)
{
    for (;;) {
        disable_interrupts();
        if (lost) {
            lost = false;
            irq_restore(true);
            return (struct input_event){.kind = INPUT_LOST};
        }
        if (count) {
            struct input_event result = events[head];
            head = (head + 1) % 256;
            --count;
            irq_restore(true);
            return result;
        }
        idle_until_interrupt();
    }
}
