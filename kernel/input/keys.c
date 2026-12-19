#include "keys.h"

// Translated set 1, US layout. Only printable keys and editing controls
// have text. Extended keys still travel through the queue as key events.
static const char lower[128] = {
    [1] = 27,    '1', '2', '3',          '4',          '5',          '6',         '7',
    '8',         '9', '0', '-',          '=',          '\b',         '\t',        'q',
    'w',         'e', 'r', 't',          'y',          'u',          'i',         'o',
    'p',         '[', ']', '\r',         [0x1e] = 'a', 's',          'd',         'f',
    'g',         'h', 'j', 'k',          'l',          ';',          39,          96,
    [0x2b] = 92, 'z', 'x', 'c',          'v',          'b',          'n',         'm',
    ',',         '.', '/', [0x37] = '*', [0x39] = ' ', [0x4a] = '-', [0x4e] = '+'};
static const char upper[128] = {
    [2] = '!', '@',          '#', '$',          '%', '^', '&',          '*',          '(', ')', '_',
    '+',       [0x1a] = '{', '}', [0x27] = ':', 34,  '~', [0x2b] = '|', [0x33] = '<', '>', '?'};

static char translate(uint16_t key, unsigned mods)
{
    if (key == 0x11c)
        return '\r';
    if (key == 0x135)
        return '/';
    if (key >= 128 || (mods & KEY_ALT))
        return 0;
    bool shifted = mods & KEY_SHIFT;
    char ch = lower[key];
    if (ch >= 'a' && ch <= 'z') {
        if (mods & KEY_CTRL)
            return ch - 'a' + 1;
        return shifted != !!(mods & KEY_CAPS) ? ch - 'a' + 'A' : ch;
    }
    if (key >= 0x47 && key <= 0x53 && (shifted != !!(mods & KEY_NUM)))
        return "789-456+1230."[key - 0x47];
    return shifted && upper[key] ? upper[key] : ch;
}

bool keyboard_decode(struct keyboard *s, uint8_t byte, struct input_event *out)
{
    if (s->skip) {
        --s->skip;
        return false;
    }
    if (byte == 0xe1) {
        s->extended = false;
        s->skip = 5; // Pause uses a six-byte sequence with embedded Ctrl.
        return false;
    }
    if (byte == 0xe0) {
        s->extended = true;
        return false;
    }
    unsigned key = (byte & 127) | (s->extended ? 256 : 0);
    s->extended = false;
    if (!key || key == 0x12a || key == 0x136)
        return false; // Ignore Print Screen's synthetic shifts.
    bool down = !(byte & 128);
    unsigned bit = 0;
    switch (key) {
    case 0x2a:
        bit = 1;
        break;
    case 0x36:
        bit = 2;
        break;
    case 0x1d:
        bit = 4;
        break;
    case 0x11d:
        bit = 8;
        break;
    case 0x38:
        bit = 16;
        break;
    case 0x138:
        bit = 32;
        break;
    case 0x3a:
        if (down && !s->caps_down)
            s->caps = !s->caps;
        s->caps_down = down;
        break;
    case 0x45:
        if (down && !s->num_down)
            s->num = !s->num;
        s->num_down = down;
        break;
    }
    if (down)
        s->held |= bit;
    else
        s->held &= ~bit;
    unsigned mods = (s->held & 3 ? KEY_SHIFT : 0) | (s->held & 12 ? KEY_CTRL : 0) |
                    (s->held & 48 ? KEY_ALT : 0) | (s->caps ? KEY_CAPS : 0) |
                    (s->num ? KEY_NUM : 0);
    *out = (struct input_event){KEY_EVENT, key, mods, down, down ? translate(key, mods) : 0};
    return true;
}
