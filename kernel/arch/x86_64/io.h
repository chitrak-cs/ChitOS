#pragma once
#include <stdint.h>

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

// Intel SDM vol. 2, RDMSR/WRMSR. ECX selects the register, EDX:EAX
// carries its value. Callers supply any register-specific ordering fences.
uint64_t read_msr(unsigned reg);
void write_msr(unsigned reg, uint64_t value);

// Aligned 32-bit accesses to UC mappings. x86 orders UC accesses. Compiler
// barriers also keep ordinary metadata on the intended side of each access.
static inline uint32_t mmio_read32(uintptr_t address)
{
    __asm__ volatile("" ::: "memory");
    uint32_t value = *(volatile uint32_t *)address;
    __asm__ volatile("" ::: "memory");
    return value;
}

static inline void mmio_write32(uintptr_t address, uint32_t value)
{
    __asm__ volatile("" ::: "memory");
    *(volatile uint32_t *)address = value;
    __asm__ volatile("" ::: "memory");
}
