#include "diag.h"
#include "interrupt.h"
#include "log.h"
#include "vm.h"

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
static _Alignas(16) uint8_t early_ist[3][IST_BYTES];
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
        tss.ist[i] = (uintptr_t)early_ist[i] + IST_BYTES;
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

void guarded_ist_init(void)
{
    for (unsigned i = 0; i < 3; i++)
        tss.ist[i] = kernel_stacks[i + 1].top;
    tss.rsp[0] = kernel_stacks[0].top;
}

bool on_df_stack(const struct interrupt_frame *frame)
{
    return (uintptr_t)frame >= tss.ist[0] - IST_BYTES &&
           (uintptr_t)frame <= tss.ist[0] - sizeof(*frame);
}

// SGDT/SIDT/STR read the live processor state, not just our intended layout.
static unsigned ist_seen;
static void check_ist(const struct interrupt_frame *f)
{
    KASSERT(f->vector == 2 || f->vector == 18);
    unsigned slot = f->vector == 2 ? 1 : 2;
    uintptr_t high = kernel_stacks[slot + 1].top, low = high - IST_BYTES;
    KASSERT((uintptr_t)f >= low && (uintptr_t)f <= high - sizeof(*f));
    KASSERT(f->rsp < low || f->rsp >= high);
    KASSERT(f->error == 0 && !(f->rflags & (1u << 9)));
    ist_seen |= 1u << slot;
}

KTEST(tables_selftest, "x86", false)
{
    struct table_ptr gdtr, idtr;
    uint16_t task, cs, ds, ss;
    __asm__ volatile("sgdt %0; sidt %1; str %2; mov %%cs,%3; mov %%ds,%4; mov %%ss,%5"
                     : "=m"(gdtr), "=m"(idtr), "=r"(task), "=r"(cs), "=r"(ds), "=r"(ss));
    KASSERT(gdtr.base == (uintptr_t)gdt && gdtr.limit == sizeof(gdt) - 1);
    KASSERT(idtr.base == (uintptr_t)idt && idtr.limit == sizeof(idt) - 1);
    KASSERT(task == TSS_SEL && cs == KERNEL_CS && ds == KERNEL_DS && ss == KERNEL_DS);
    for (unsigned i = 0; i < VECTOR_COUNT; i++) {
        const struct gate *gate = &idt[i];
        uintptr_t target =
            gate->low | ((uintptr_t)gate->middle << 16) | ((uintptr_t)gate->high << 32);
        KASSERT(target == vector_entries[i] && gate->selector == KERNEL_CS);
        KASSERT(gate->attributes == 0x8e && !gate->reserved && gate->ist == ist_index(i));
        if (i)
            KASSERT(target != vector_entries[i - 1]);
    }
    KASSERT(idt[8].ist == 1 && tss.ist[0] == kernel_stacks[1].top);
    ist_seen = 0;
    interrupt_set_handler(2, check_ist);
    interrupt_set_handler(18, check_ist);
    // Synthetic entries only. Neither vector takes a hardware error code.
    __asm__ volatile("int $2; int $18" : : : "memory", "cc");
    interrupt_set_handler(2, NULL);
    interrupt_set_handler(18, NULL);
    KASSERT(ist_seen == 6);
    kprintf("Verified GDTR IDTR TR selectors, 256 gates and IST2/IST3 returns\r\n");
}
