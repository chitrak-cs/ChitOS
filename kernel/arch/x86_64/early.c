#include "early.h"
#include <stdint.h>

// QEMU PC COM1. TI PC16550D, Register Set, Divisor Latch, LCR and LSR tables.
enum { COM1 = 0x3f8, LCR = 3, LSR = 5, DLAB = 0x80, THRE = 0x20, FORMAT_8N1 = 3 };

// Intel SDM vol. 2, IN and OUT. AL carries data, DX the port.
// The compiler barrier keeps memory operations ordered across port accesses.
static inline void out8(uint16_t port, uint8_t byte)
{
    __asm__ volatile("outb %0, %1" : : "a"(byte), "Nd"(port) : "memory");
}

static inline uint8_t in8(uint16_t port)
{
    uint8_t byte;
    __asm__ volatile("inb %1, %0" : "=a"(byte) : "Nd"(port) : "memory");
    return byte;
}

void debug_write(const char *text)
{
    while (*text)
        out8(0xe9, *text++); // QEMU isa-debugcon, iobase 0xe9.
}

void serial_init(void)
{
    out8(COM1 + LCR, FORMAT_8N1);
    out8(COM1 + 1, 0); // Disable UART interrupts.
    out8(COM1 + LCR, DLAB);
    out8(COM1, 1); // 1.8432 MHz / 16 / 1 = 115200 baud.
    out8(COM1 + 1, 0);
    out8(COM1 + LCR, FORMAT_8N1);
    out8(COM1 + 2, 0x07); // Enable FIFO and clear both queues.
}

void serial_write(const char *text)
{
    while (*text) {
        // Before clocks exist, limit the number of port reads per byte.
        unsigned budget = 100000;
        for (;;) {
            uint8_t status = in8(COM1 + LSR);
            if (status == 0xff || --budget == 0) {
                debug_write("CHITOS-FAIL COM1 unavailable\n");
                halt();
            }
            if (status & THRE)
                break;
        }
        out8(COM1, *text++);
    }
}

// Intel SDM vol. 2, CLI and HLT. No arguments or return. IF remains clear.
// The saved RIP after HLT lets the test harness confirm a deliberate halt.
__attribute__((noinline)) _Noreturn void halt(void)
{
    __asm__ volatile("cli\n"
                     "1: hlt\n"
                     ".global chitos_halted\n"
                     "chitos_halted: jmp 1b"
                     :
                     :
                     : "memory");
    __builtin_unreachable();
}
