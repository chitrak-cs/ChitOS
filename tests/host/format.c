#include "format.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define MATCH(...)                                                                                 \
    do {                                                                                           \
        char actual[128], expected[128];                                                           \
        int n = snprintf(expected, sizeof(expected), __VA_ARGS__);                                 \
        assert(n >= 0 && ksnprintf(actual, sizeof(actual), __VA_ARGS__) == (size_t)n);             \
        assert(!memcmp(actual, expected, (size_t)n + 1));                                          \
    } while (0)

int main(void)
{
    MATCH("%c %s %% %i %u %x %X", '!', "kernel", -1, UINT_MAX, 0xabu, 0xcdu);
    MATCH("%hhd %hd %ld %lld %zd", -128, -32768, LONG_MIN, LLONG_MIN, (ptrdiff_t)-7);
    MATCH("%hhu %hu %lu %llu %zu", 255, 65535, ULONG_MAX, ULLONG_MAX, (size_t)123);
    MATCH("%08d [%-8s] [%7.3s] %.0s %016llx", -21, "abc", "abcdef", "test", 42ULL);
    MATCH("%p %c %c", (void *)0x1234, 0, 'a');
    const char exact[3] = {'a', 'b', 'c'};
    MATCH("%.3s", exact);
    char buf[4];
    assert(ksnprintf(buf, sizeof(buf), "12345") == 5 && !strcmp(buf, "123"));
    assert(ksnprintf(NULL, 0, "%u", 22U) == 2);
    assert(ksnprintf(buf, 1, "%c", 'a') == 1 && buf[0] == 0);
    puts("PASS  formatter vs host libc, integer limits, precision and truncation");
}
