#include "early.h"
#include "io.h"

// QEMU PC COM1. TI PC16550D, Register Set, Divisor Latch, LCR and LSR tables.
enum { COM1 = 0x3f8, LCR = 3, LSR = 5, DLAB = 0x80, THRE = 0x20, FORMAT_8N1 = 3 };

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

// QEMU hw/misc/debugexit.c, isa-debug-exit. The harness assigns port 0xf4.
// OUT uses EAX as the value, and does not alter IF or the stack.
_Noreturn void test_exit(unsigned code)
{
    __asm__ volatile("outl %0, $0xf4" : : "a"(code) : "memory");
    halt();
}

void disable_interrupts(void)
{
    __asm__ volatile("cli" : : : "memory");
}

uint64_t read_msr(unsigned reg)
{
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(reg) : "memory");
    return ((uint64_t)hi << 32) | lo;
}

void write_msr(unsigned reg, uint64_t value)
{
    __asm__ volatile("wrmsr" : : "c"(reg), "a"((uint32_t)value), "d"(value >> 32) : "memory");
}

// Save just IF. Each push/pop pair restores RSP and the compiler barriers
// keep accesses to interrupt-owned state inside the critical section.
bool interrupts_enabled(void)
{
    uintptr_t flags;
    __asm__ volatile("pushfq; popq %0" : "=r"(flags) : : "memory");
    return (flags & (1u << 9)) != 0;
}

bool irq_save(void)
{
    bool enabled = interrupts_enabled();
    disable_interrupts();
    return enabled;
}

void irq_restore(bool enabled)
{
    if (enabled)
        __asm__ volatile("sti; nop" : : : "memory");
}

// Intel SDM Vol. 2, STI and HLT. The STI interrupt shadow covers HLT.
// No arguments or clobbered registers. IF clear on entry, set on return.
void idle_until_interrupt(void)
{
    __asm__ volatile("sti; hlt" ::: "memory");
}
