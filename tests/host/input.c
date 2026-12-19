#include "early.h"
#include "keys.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static bool enabled;
bool irq_save(void)
{
    bool old = enabled;
    enabled = false;
    return old;
}
void disable_interrupts(void)
{
    enabled = false;
}
void irq_restore(bool old)
{
    assert(!enabled);
    enabled = old;
}

void idle_until_interrupt(void)
{
    assert(!enabled);
    input_serial('!');
    enabled = true;
}

static struct keyboard state;
static struct input_event key(uint8_t code)
{
    struct input_event event;
    assert(keyboard_decode(&state, code, &event));
    assert(event.kind == KEY_EVENT && event.pressed == !(code & 128));
    if (!event.pressed)
        assert(!event.text);
    return event;
}
static void prefix(uint8_t byte)
{
    struct input_event event;
    assert(!keyboard_decode(&state, byte, &event));
}

int main(void)
{
    assert(key(0x1e).text == 'a');
    key(0x2a);
    key(0x36);
    key(0xaa);
    assert(key(0x1e).text == 'A' && key(2).text == '!');
    key(0xb6);
    key(0x3a);
    key(0x3a);
    key(0xba);
    assert(key(0x1e).text == 'A' && key(2).text == '1');
    key(0x2a);
    assert(key(0x1e).text == 'a' && key(0x0c).text == '_');
    key(0xaa);
    key(0x3a);
    key(0xba);
    prefix(0xe0);
    assert(key(0x1d).modifiers == KEY_CTRL);
    assert(key(0x2e).text == 3);
    prefix(0xe0);
    assert(!key(0x9d).modifiers);
    prefix(0xe0);
    assert(key(0x48).code == 0x148);
    prefix(0xe0);
    assert(!key(0xc8).pressed);
    prefix(0xe0);
    assert(key(0x1c).text == '\r');
    prefix(0xe0);
    assert(key(0x35).text == '/');
    prefix(0xe0);
    assert(key(0x38).modifiers == KEY_ALT && !key(0x10).text);
    prefix(0xe0);
    key(0xb8);
    prefix(0xe0);
    prefix(0x2a);
    assert(!key(0x1e).modifiers);
    const uint8_t pause[] = {0xe1, 0x1d, 0x45, 0xe1, 0x9d, 0xc5};
    for (unsigned i = 0; i < sizeof(pause); ++i)
        prefix(pause[i]);
    assert(!key(0x47).text);
    key(0x45);
    assert(key(0x47).text == '7');
    for (unsigned i = 0; i < 1024; ++i) {
        input_serial('s');
        input_scancode(0x25);
        input_scancode(0xa5);
        struct input_event first = input_wait();
        assert(first.kind == SERIAL_BYTE && first.text == 's');
        assert(input_wait().text == 'k');
        assert(!input_wait().pressed && enabled);
    }
    for (unsigned i = 0; i < 257; ++i)
        input_serial('x');
    assert(input_wait().kind == INPUT_LOST && input_wait().text == 'x');
    assert(input_wait().text == '!' && enabled);
    struct input_stats stats = input_stats();
    assert(stats.lost == 1 && stats.serial == 1282 && stats.keys == 2048);
    puts("PASS  set 1 US keys, E0, modifiers, mixed input, wrap, overflow and idle wakeup");
}
