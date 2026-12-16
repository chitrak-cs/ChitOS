#pragma once
#include <stdarg.h>
#include <stddef.h>

typedef void (*emit_fn)(char byte, void *context);
void kvformat(emit_fn emit, void *context, const char *fmt, va_list args);
size_t ksnprintf(char *dst, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
