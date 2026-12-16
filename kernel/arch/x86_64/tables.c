#include "diag.h"
#include "interrupt.h"
#include "log.h"

// Intel SDM vol. 3A, Segment Descriptors, 64-Bit Mode TSS, IA-32e Mode IDT.
// These tables belong to the bootstrap CPU. No interrupt source is enabled.
struct __attribute__((packed)) tss64 {
    uint32_t reserved0;
    uint64_t rsp[3], reserved1, ist[7], reserved2;
    uint16_t reserved3, io_map;
};
struct __attribute__((packed)) table_ptr {
    uint16_t limit;
    uintptr_t base;
};
struct gate {
    uint16_t low, selector;
    uint8_t ist, attributes;
    uint16_t middle;
    uint32_t high, reserved;
};
_Static_assert(sizeof(struct tss64) == 104 && offsetof(struct tss64, ist) == 36, "TSS ABI");
_Static_assert(sizeof(struct gate) == 16 && sizeof(struct table_ptr) == 10, "IDT ABI");

static _Alignas(16) struct tss64 tss;
static _Alignas(16) uint8_t stacks[3][16384];
static _Alignas(16) struct gate idt[VECTOR_COUNT];
static _Alignas(16) uint64_t gdt[] = {
    0,
    0x00af9a000000ffff,
    0x00cf92000000ffff, // Ring 0 code, data
    0x00cff2000000ffff,
    0x00affa000000ffff, // SYSRET requires user data before code
    0,
    0 // 16-byte available 64-bit TSS
};
extern const uintptr_t vector_entries[VECTOR_COUNT];
extern void load_tables(const struct table_ptr *gdtr, const struct table_ptr *idtr);

static unsigned ist_index(unsigned vector)
{
    switch (vector) {
    case 8:
        return 1;
    case 2:
        return 2;
    case 18:
        return 3;
    default:
        return 0;
    }
}

void interrupt_init(void)
{
    tss.io_map = sizeof(tss); // Outside the descriptor limit. No I/O bitmap.
    for (unsigned i = 0; i < 3; i++)
        tss.ist[i] = (uintptr_t)stacks[i] + sizeof(stacks[i]);
    uintptr_t base = (uintptr_t)&tss;
    gdt[TSS_SEL / 8] = (sizeof(tss) - 1) | ((base & 0xffffff) << 16) | (0x89ull << 40) |
                       ((base & 0xff000000) << 32);
    gdt[TSS_SEL / 8 + 1] = base >> 32;
    for (unsigned i = 0; i < VECTOR_COUNT; i++) {
        uintptr_t target = vector_entries[i];
        idt[i] = (struct gate){.low = target,
                               .selector = KERNEL_CS,
                               .ist = ist_index(i),
                               .attributes = 0x8e,
                               .middle = target >> 16,
                               .high = target >> 32};
    }
    const struct table_ptr gdtr = {sizeof(gdt) - 1, (uintptr_t)gdt};
    const struct table_ptr idtr = {sizeof(idt) - 1, (uintptr_t)idt};
    load_tables(&gdtr, &idtr);
    log_message(INFO, "tables", "GDT + TSS / IDT=256 IST=3 IF=0");
}
