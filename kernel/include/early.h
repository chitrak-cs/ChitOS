#pragma once

void serial_init(void);
void serial_write(const char *text);
void debug_write(const char *text);
_Noreturn void halt(void);
