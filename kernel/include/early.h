#pragma once
#include <stdbool.h>

void serial_init(void);
void serial_write(const char *text);
void debug_write(const char *text);
_Noreturn void halt(void);
_Noreturn void test_exit(unsigned code);
void disable_interrupts(void);
void dump_registers(void);
bool interrupts_enabled(void);
bool irq_save(void);
// Pair with irq_save while IF is still clear. Only IRQ setup may enable initially.
void irq_restore(bool enabled);
// Caller checked for work with IF clear. Returns with IF set after wakeup.
void idle_until_interrupt(void);
