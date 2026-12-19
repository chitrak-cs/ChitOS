#pragma once
#include "input.h"

struct keyboard {
    bool extended;
    uint8_t skip;
    uint8_t held;
    bool caps, num, caps_down, num_down;
};

bool keyboard_decode(struct keyboard *state, uint8_t byte, struct input_event *out);
