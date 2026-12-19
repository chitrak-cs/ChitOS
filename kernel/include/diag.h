#pragma once
#include <stdbool.h>
#include <stdint.h>

void panic_begin(void);
void print_symbol(uintptr_t pc);
_Noreturn void panic_finish(uintptr_t frame, uintptr_t fault_pc);
void panic_init(uintptr_t top);
_Noreturn void panic(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define KASSERT(condition)                                                                         \
    do {                                                                                           \
        if (!(condition))                                                                          \
            panic("assertion %s at %s:%d", #condition, __FILE__, __LINE__);                        \
    } while (0)
#define BUG_ON(condition) KASSERT(!(condition))

struct ktest {
    const char *name;
    const char *subsystem;
    void (*run)(void);
    bool expects_panic;
};
#define KTEST(fn, area, expected)                                                                  \
    static void fn(void) __attribute__((noinline));                                                \
    static const struct ktest record_##fn                                                          \
        __attribute__((used, section(".ktest"), aligned(8))) = {#fn, area, fn, expected};          \
    static void fn(void)
void ktest_shell(const char *name);
void ktest_select(const char *cmdline);
extern const struct ktest *running_test;
