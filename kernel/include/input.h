#pragma once
#include <stdbool.h>
#include <stdint.h>

// One BSP queue preserves arrival order across COM1 and the keyboard.
// An extended set-1 key has bit 8 set. Releases retain identity but no text.
enum { KEY_SHIFT = 1, KEY_CTRL = 2, KEY_ALT = 4, KEY_CAPS = 8, KEY_NUM = 16 };
enum input_kind { SERIAL_BYTE, KEY_EVENT, INPUT_LOST };
struct input_event {
    enum input_kind kind;
    uint16_t code;
    uint8_t modifiers;
    bool pressed;
    char text;
};

struct input_stats {
    uint64_t serial, keys, lost;
};

void input_init(void);
bool keyboard_ready(void);
void keyboard_reset_system(void);
struct input_event input_wait(void);
struct input_stats input_stats(void);
void input_serial(uint8_t byte);
void input_scancode(uint8_t byte);
void input_error(void);
