#pragma once
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

void log_set_clock(uint64_t (*read_ms)(void));

enum level { DEBUG, INFO, WARN, ERROR };
typedef void (*sink_fn)(const char *text);
bool log_register(sink_fn sink);
void log_replay(void);
void log_dump(sink_fn sink);
void kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void log_message(enum level level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
void emergency_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void emergency_vprintf(const char *fmt, va_list ap);
