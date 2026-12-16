#pragma once

void serial_init(void);
void serial_write(const char *text);
void debug_write(const char *text);
_Noreturn void halt(void);
_Noreturn void test_exit(unsigned code);
void disable_interrupts(void);
void dump_registers(void);
