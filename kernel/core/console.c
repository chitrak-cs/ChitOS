#include "console.h"
#include "string.h"
#include <limine.h>

// PSF2 specification, header and bitmap data. The two built-in fonts use
// a direct ASCII index, eight bits per row with the leftmost pixel first.
enum { W = 8, H = 16, BG = 0x0e1726, FG = 0xd5e0f1, ACCENT = 0x5de4be };
static struct {
    struct limine_framebuffer fb;
    const uint8_t *glyphs;
    unsigned scale, bytes, columns, rows, left, top, col, row;
    uint32_t ink, paper;
} screen;

static uint32_t channel(uint32_t component, unsigned bits, unsigned shift)
{
    return ((component & 255) * ((1u << bits) - 1) / 255) << shift;
}

static uint32_t native(uint32_t rgb)
{
    const struct limine_framebuffer *fb = &screen.fb;
    return channel(rgb >> 16, fb->red_mask_size, fb->red_mask_shift) |
           channel(rgb >> 8, fb->green_mask_size, fb->green_mask_shift) |
           channel(rgb, fb->blue_mask_size, fb->blue_mask_shift);
}

void console_color(uint32_t rgb)
{
    screen.ink = native(rgb);
}

static uint8_t *line(unsigned y)
{
    return (uint8_t *)screen.fb.address + y * screen.fb.pitch;
}

static void pixel(unsigned x, unsigned y, uint32_t color)
{
    volatile uint8_t *p = line(y) + x * screen.bytes;
    for (unsigned i = 0; i < screen.bytes; i++)
        p[i] = (uint8_t)(color >> (8 * i));
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, uint32_t color)
{
    for (unsigned j = 0; j < h; j++)
        for (unsigned i = 0; i < w; i++)
            pixel(x + i, y + j, color);
}

static void glyph(unsigned col, unsigned row, unsigned char c)
{
    const uint8_t *data = screen.glyphs + H * (c < 128 ? c : '?');
    unsigned scale = screen.scale;
    unsigned x = screen.left + col * W * scale, y = screen.top + row * H * scale;
    for (unsigned j = 0; j < H * scale; j++)
        for (unsigned i = 0; i < W * scale; i++)
            pixel(x + i, y + j,
                  (data[j / scale] & (0x80 >> (i / scale))) ? screen.ink : screen.paper);
}

static void cursor(uint32_t color)
{
    fill(screen.left + screen.col * W * screen.scale,
         screen.top + ((screen.row + 1) * H - 2) * screen.scale, W * screen.scale, 2 * screen.scale,
         color);
}

static void newline(void)
{
    screen.col = 0;
    if (++screen.row != screen.rows)
        return;
    --screen.row;
    unsigned height = H * screen.scale, width = screen.columns * W * screen.scale;
    size_t offset = screen.left * screen.bytes;
    for (unsigned i = 0; i < height * screen.row; i++) {
        unsigned y = screen.top + i;
        memmove(line(y) + offset, line(y + height) + offset, width * screen.bytes);
    }
    fill(screen.left, screen.top + screen.row * height, width, height, screen.paper);
}

void console_write(const char *text)
{
    cursor(screen.paper);
    while (*text) {
        unsigned char c = *text++;
        if (c == '\n')
            newline();
        else if (c == '\b') {
            if (screen.col)
                --screen.col;
        } else if (c == '\r')
            screen.col = 0;
        else {
            glyph(screen.col++, screen.row, c);
            if (screen.col == screen.columns)
                newline();
        }
    }
    cursor(native(ACCENT));
}

// Limine protocol 877c2d4, Framebuffer Feature. Pitch is measured in bytes.
bool console_init(struct limine_framebuffer *fb, const uint8_t *font, size_t size)
{
    uint32_t header[8];
    if (!font || size < sizeof(header) || !fb || !fb->address)
        return false;
    memcpy(header, font, sizeof(header));
    if (header[0] != 0x864ab572 || header[1] || header[2] < sizeof(header) || header[2] > size ||
        header[4] < 128 || header[5] != H || header[6] != H || header[7] != W ||
        header[4] > (size - header[2]) / H)
        return false;
    if (fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        (fb->bpp != 32 && fb->bpp != 24 && fb->bpp != 16) || fb->width < 80 || fb->height < 64 ||
        fb->width > 16384 || fb->height > 16384 || fb->pitch < fb->width * (fb->bpp / 8) ||
        fb->pitch > SIZE_MAX / fb->height)
        return false;
    unsigned used = 0;
    const unsigned sizes[] = {fb->red_mask_size, fb->green_mask_size, fb->blue_mask_size};
    const unsigned shifts[] = {fb->red_mask_shift, fb->green_mask_shift, fb->blue_mask_shift};
    for (unsigned i = 0; i < 3; i++) {
        if (!sizes[i] || sizes[i] > 16 || shifts[i] + sizes[i] > fb->bpp)
            return false;
        unsigned mask = ((1u << sizes[i]) - 1) << shifts[i];
        if (used & mask)
            return false;
        used |= mask;
    }
    // Limine request revision 0 only promises fields through the masks.
    memcpy(&screen.fb, fb, offsetof(struct limine_framebuffer, unused));
    screen.glyphs = font + header[2];
    screen.bytes = fb->bpp / 8;
    screen.scale = fb->width >= 1216 && fb->height >= 640 ? 2 : 1;
    screen.left = 2 * W * screen.scale;
    screen.top = H * screen.scale;
    screen.columns = fb->width / (W * screen.scale) - 4;
    screen.rows = fb->height / (H * screen.scale) - 2;
    console_clear();
    return true;
}

void console_clear(void)
{
    struct limine_framebuffer *fb = &screen.fb;
    screen.row = screen.col = 0;
    screen.paper = native(BG);
    console_color(FG);
    fill(0, 0, fb->width, fb->height, screen.paper);
    fill(0, 0, fb->width, 3 * screen.scale, native(ACCENT));
}
