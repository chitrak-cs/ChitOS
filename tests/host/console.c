#include "console.h"
#include "early.h"
#include "log.h"
#include <assert.h>
#include <limine.h>
#include <stdio.h>
#include <string.h>

static bool enabled = true;
bool irq_save(void)
{
    bool old = enabled;
    enabled = false;
    return old;
}

void irq_restore(bool old)
{
    assert(!enabled);
    enabled = old;
}

static uint64_t test_timestamp(void)
{
    assert(!enabled);
    return 123004;
}

static char saved[4097];
static size_t copied;
static void collect(const char *text)
{
    assert(!enabled);
    while (*text) {
        assert(copied < sizeof(saved) - 1);
        saved[copied++] = *text++;
    }
    saved[copied] = 0;
}

int main(void)
{
    uint8_t font[32 + 128 * 16];
    FILE *file = fopen("build/chitos.psf", "rb");
    assert(file && fread(font, 1, sizeof(font), file) == sizeof(font));
    fclose(file);
    enum { WIDTH = 80, HEIGHT = 64, PITCH = WIDTH * 3 + 7 };
    uint8_t pixels[HEIGHT][PITCH];
    memset(pixels, 0x5a, sizeof(pixels));
    struct limine_framebuffer fb = {.address = pixels,
                                    .width = WIDTH,
                                    .height = HEIGHT,
                                    .pitch = PITCH,
                                    .bpp = 24,
                                    .memory_model = LIMINE_FRAMEBUFFER_RGB,
                                    .red_mask_size = 8,
                                    .red_mask_shift = 0,
                                    .green_mask_size = 8,
                                    .green_mask_shift = 8,
                                    .blue_mask_size = 8,
                                    .blue_mask_shift = 16};
    assert(!console_init(&fb, font, sizeof(font) - 1));
    assert(console_init(&fb, font, sizeof(font)));
    console_color(0xff0000);
    console_write("A\nB\n");
    // A two-row console must scroll the B to the first row.
    for (unsigned y = 0; y < 16; ++y) {
        unsigned bits = font[32 + 'B' * 16 + y];
        for (unsigned x = 0; x < 8; ++x) {
            uint8_t *p = &pixels[16 + y][(16 + x) * 3];
            if (bits & (0x80 >> x))
                assert(p[0] == 255 && p[1] == 0 && p[2] == 0);
            else
                assert(p[0] == 14 && p[1] == 23 && p[2] == 38);
        }
    }
    console_clear();
    uint8_t blank[sizeof(pixels)];
    console_write("");
    memcpy(blank, pixels, sizeof(blank));
    console_write("x\b \b");
    assert(!memcmp(pixels, blank, sizeof(blank)));
    console_write("0123456789 abc def\n\n\n");
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned i = WIDTH * 3; i < PITCH; ++i)
            assert(pixels[y][i] == 0x5a);
    fb.red_mask_shift = 8;
    assert(!console_init(&fb, font, sizeof(font)));
    fb.red_mask_shift = 0;
    fb.pitch = WIDTH * 3 - 1;
    assert(!console_init(&fb, font, sizeof(font)));

    log_message(WARN, "boot", "before sinks");
    log_dump(collect);
    assert(strstr(saved, "WARN") && strstr(saved, "before sinks"));
    for (int i = 0; i < 4150; i++)
        kprintf("%c", 'a' + i % 26);
    copied = 0;
    log_dump(collect);
    assert(copied == 4096);
    for (unsigned i = 0; i < 4096; ++i)
        assert(saved[i] == 'a' + (i + 54) % 26);
    copied = 0;
    assert(log_register(collect) && !log_register(collect));
    log_message(ERROR, "io", "value=%d", -99);
    assert(strstr(saved, "ERROR") && strstr(saved, "value=-99"));
    assert(enabled);
    log_set_clock(test_timestamp);
    log_message(INFO, "time", "active");
    assert(strstr(saved, "[123.004] INFO"));
    enabled = false;
    kprintf("disabled");
    assert(!enabled);
    copied = 0;
    log_replay();
    assert(copied == 4096 && strstr(saved, "[123.004] INFO") && !enabled);
    puts("PASS  console scrolling, RGB layout, pitch, invalid inputs, ring wrap and sink "
         "registration");
}
