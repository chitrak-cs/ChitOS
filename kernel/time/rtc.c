#include "clock.h"
#include "string.h"

// DS12887 status A/B. A set UIP or SET bit invalidates the whole sample.
// Read only the calendar and mode registers. Reading status C would clear IRQs.
struct sample {
    uint8_t second, minute, hour, day, month, year, century, mode;
};

static bool capture(uint8_t (*read)(uint8_t), uint8_t century, struct sample *s)
{
    if (read(0x0a) & 0x80)
        return false;
    s->mode = read(0x0b);
    if (s->mode & 0x80)
        return false;
    s->second = read(0);
    s->minute = read(2);
    s->hour = read(4);
    s->day = read(7);
    s->month = read(8);
    s->year = read(9);
    s->century = century ? read(century) : 0;
    return !(read(0x0a) & 0x80);
}

static unsigned decode(uint8_t value, bool binary)
{
    if (binary)
        return value;
    if ((value & 15) > 9 || (value >> 4) > 9)
        return 256;
    return (value >> 4) * 10 + (value & 15);
}

static bool calendar(const struct sample *s, bool has_century, struct wall_time *out)
{
    bool binary = s->mode & 4, h24 = s->mode & 2;
    unsigned hour = decode(s->hour & 0x7f, binary);
    bool pm = s->hour & 0x80;
    if (h24 ? (pm || hour > 23) : (!hour || hour > 12))
        return false;
    if (!h24)
        hour = hour % 12 + (pm ? 12 : 0);
    unsigned year = decode(s->year, binary);
    unsigned century = has_century ? decode(s->century, binary) : 20;
    if (year > 99 || !century || century > 99)
        return false;
    year += century * 100;
    unsigned month = decode(s->month, binary), day = decode(s->day, binary);
    unsigned minute = decode(s->minute, binary), second = decode(s->second, binary);
    static const unsigned days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = !(year % 4) && (year % 100 || !(year % 400));
    if (!month || month > 12 || !day || day > days[month - 1] + (month == 2 && leap) ||
        minute > 59 || second > 59)
        return false;
    *out = (struct wall_time){year, month, day, hour, minute, second};
    return true;
}

bool rtc_read(uint8_t (*read)(uint8_t), uint8_t century, struct wall_time *out)
{
    if (century && (century < 0x0e || century >= 0x80))
        return false;
    struct sample a, b;
    for (unsigned tries = 0; tries < 100000; ++tries) {
        if (capture(read, century, &a) && capture(read, century, &b) && !memcmp(&a, &b, sizeof(a)))
            return calendar(&a, century != 0, out);
    }
    return false;
}
