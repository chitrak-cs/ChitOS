#include "format.h"
#include <stdbool.h>
#include <stdint.h>

enum length { NORMAL, CHAR, SHORT, LONG, LONGLONG, SIZE };

static unsigned decimal(const char **p)
{
    unsigned n = 0;
    while (**p >= '0' && **p <= '9') {
        // Bound work even for excessive widths in a diagnostic string.
        if (n < 4096)
            n = n * 10 + (*(*p)++ - '0');
        else
            ++*p;
    }
    return n > 4096 ? 4096 : n;
}

void kvformat(emit_fn emit, void *context, const char *fmt, va_list args)
{
    while (*fmt) {
        if (*fmt != '%') {
            emit(*fmt++, context);
            continue;
        }
        ++fmt;
        bool left = false, zero = false;
        while (*fmt == '-' || *fmt == '0') {
            left |= *fmt == '-';
            zero |= *fmt++ == '0';
        }
        unsigned width = decimal(&fmt);
        size_t precision = SIZE_MAX;
        if (*fmt == '.') {
            ++fmt;
            precision = decimal(&fmt);
        }
        enum length length = NORMAL;
        if (*fmt == 'h') {
            ++fmt;
            length = SHORT;
            if (*fmt == 'h') {
                ++fmt;
                length = CHAR;
            }
        } else if (*fmt == 'l') {
            ++fmt;
            length = LONG;
            if (*fmt == 'l') {
                ++fmt;
                length = LONGLONG;
            }
        } else if (*fmt == 'z') {
            ++fmt;
            length = SIZE;
        }
        if (!*fmt) {
            emit('%', context);
            return;
        }
        char kind = *fmt++;
        char digits[21];
        const char *body = digits;
        size_t count = 0;
        const char *prefix = "";
        unsigned prefix_len = 0;
        bool numeric = false;
        if (kind == 's') {
            body = va_arg(args, const char *);
            if (!body)
                body = "(null)";
            while (count < precision && body[count])
                ++count;
        } else if (kind == 'c' || kind == '%') {
            digits[count++] = kind == '%' ? '%' : (char)va_arg(args, int);
        } else if (kind == 'd' || kind == 'i' || kind == 'u' || kind == 'x' || kind == 'X' ||
                   kind == 'p') {
            numeric = true;
            uint64_t value;
            if (kind == 'p') {
                value = (uintptr_t)va_arg(args, void *);
                prefix = "0x";
                prefix_len = 2;
            } else if (kind == 'd' || kind == 'i') {
                int64_t signed_value;
                switch (length) {
                case CHAR:
                    signed_value = (signed char)va_arg(args, int);
                    break;
                case SHORT:
                    signed_value = (short)va_arg(args, int);
                    break;
                case LONG:
                    signed_value = va_arg(args, long);
                    break;
                case LONGLONG:
                    signed_value = va_arg(args, long long);
                    break;
                case SIZE:
                    signed_value = va_arg(args, ptrdiff_t);
                    break;
                default:
                    signed_value = va_arg(args, int);
                }
                value = (uint64_t)signed_value;
                if (signed_value < 0) {
                    prefix = "-";
                    prefix_len = 1;
                    value = 0 - value;
                }
            } else {
                switch (length) {
                case CHAR:
                    value = (unsigned char)va_arg(args, int);
                    break;
                case SHORT:
                    value = (unsigned short)va_arg(args, int);
                    break;
                case LONG:
                    value = va_arg(args, unsigned long);
                    break;
                case LONGLONG:
                    value = va_arg(args, unsigned long long);
                    break;
                case SIZE:
                    value = va_arg(args, size_t);
                    break;
                default:
                    value = va_arg(args, unsigned);
                }
            }
            unsigned base = kind == 'p' || kind == 'x' || kind == 'X' ? 16 : 10;
            const char *alphabet = kind == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            do {
                digits[sizeof(digits) - ++count] = alphabet[value % base];
                value /= base;
            } while (value);
            body = digits + sizeof(digits) - count;
        } else {
            digits[count++] = '%';
            digits[count++] = kind;
        }
        size_t pad = width > count + prefix_len ? width - count - prefix_len : 0;
        bool fill = numeric && zero && !left;
        if (!left && !fill)
            for (size_t i = 0; i < pad; i++)
                emit(' ', context);
        while (*prefix)
            emit(*prefix++, context);
        if (fill)
            for (size_t i = 0; i < pad; i++)
                emit('0', context);
        for (size_t i = 0; i < count; i++)
            emit(body[i], context);
        if (left)
            for (size_t i = 0; i < pad; i++)
                emit(' ', context);
    }
}

struct buffer {
    char *dst;
    size_t size, count;
};

static void append(char c, void *context)
{
    struct buffer *b = context;
    if (b->count + 1 < b->size)
        b->dst[b->count] = c;
    b->count++;
}

size_t ksnprintf(char *dst, size_t size, const char *fmt, ...)
{
    struct buffer b = {dst, size, 0};
    va_list ap;
    va_start(ap, fmt);
    kvformat(append, &b, fmt, ap);
    va_end(ap);
    if (size)
        dst[b.count < size ? b.count : size - 1] = 0;
    return b.count;
}
