#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct limine_framebuffer;
bool console_init(struct limine_framebuffer *fb, const uint8_t *font, size_t size);
void console_clear(void);
void console_write(const char *text);
void console_color(uint32_t rgb);
