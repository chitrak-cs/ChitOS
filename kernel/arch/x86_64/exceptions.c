#include "diag.h"
#include "early.h"
#include "interrupt.h"
#include "log.h"

// Only the boot CPU writes this table, with maskable interrupts disabled.
static interrupt_handler handlers[VECTOR_COUNT];

void interrupt_set_handler(uint8_t vector, interrupt_handler handler)
{
    KASSERT(vector != 8 && vector != 14);
    handlers[vector] = handler;
}

static const char *const exceptions[32] = {
    "#DE",      "#DB",      "NMI",      "#BP",      "#OF",
    "#BR",      "#UD",      "#NM",      "#DF",      "coprocessor overrun",
    "#TS",      "#NP",      "#SS",      "#GP",      "#PF",
    "reserved", "#MF",      "#AC",      "#MC",      "#XM",
    "#VE",      "#CP",      "reserved", "reserved", "reserved",
    "reserved", "reserved", "reserved", "#HV",      "#VC",
    "#SX",      "reserved"};

static void decode(const struct interrupt_frame *f, uintptr_t cr2)
{
    uint64_t e = f->error;
    // Intel SDM vol. 3A, Page-Fault Exceptions and Error Code.
    if (f->vector == 14) {
        emergency_printf(
            "CR2=0x%lx present=%lu write=%lu user=%lu reserved=%lu fetch=%lu pk=%lu\r\n", cr2,
            e & 1, (e >> 1) & 1, (e >> 2) & 1, (e >> 3) & 1, (e >> 4) & 1, (e >> 5) & 1);
    } else if (f->vector >= 10 && f->vector <= 13) {
        if (!e)
            emergency_printf("selector=none\r\n");
        else
            emergency_printf("selector table=%s index=%lu external=%lu\r\n",
                             (e & 2)   ? "IDT"
                             : (e & 4) ? "LDT"
                                       : "GDT",
                             e >> 3, e & 1);
    }
}

// M18 can resolve a user fault or terminate its task. Supervisor faults
// remain fatal even if the failing access targets a lower-half address.
static bool user_page_fault(const struct interrupt_frame *frame, uintptr_t address)
{
    (void)frame;
    (void)address;
    return false;
}

void interrupt_dispatch(const struct interrupt_frame *f)
{
    uintptr_t cr2;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    if (f->vector == 14 && (f->cs & 3) == 3 && user_page_fault(f, cr2))
        return;
    if (f->vector < VECTOR_COUNT && f->vector != 8 && handlers[f->vector]) {
        handlers[f->vector](f);
        return;
    }
    const char *name = f->vector < 32 ? exceptions[f->vector] : "unexpected interrupt";
    panic_begin();
    emergency_printf("%s vector=%lu error=0x%lx\r\n", name, f->vector, f->error);
    decode(f, cr2);
    if (f->vector == 8)
        emergency_printf("DF IST1=%d frame=0x%lx CR2=0x%lx\r\n", on_df_stack(f), (uintptr_t)f, cr2);
    emergency_printf("RIP=%p ", (void *)f->rip);
    print_symbol(f->rip);
    emergency_printf("\r\nRSP=%lx CS=%lx SS=%lx RFLAGS=%lx\r\n", f->rsp, f->cs, f->ss, f->rflags);
    emergency_printf("RAX=%lx RBX=%lx RCX=%lx RDX=%lx\r\n"
                     "RSI=%lx RDI=%lx RBP=%lx\r\n"
                     "R8=%lx R9=%lx R10=%lx R11=%lx\r\n"
                     "R12=%lx R13=%lx R14=%lx R15=%lx\r\n",
                     f->rax, f->rbx, f->rcx, f->rdx, f->rsi, f->rdi, f->rbp, f->r8, f->r9, f->r10,
                     f->r11, f->r12, f->r13, f->r14, f->r15);
    uintptr_t cr0, cr3, cr4;
    __asm__ volatile("mov %%cr0, %0; mov %%cr3, %1; mov %%cr4, %2"
                     : "=r"(cr0), "=r"(cr3), "=r"(cr4));
    emergency_printf("CR0=%lx CR3=%lx CR4=%lx\r\n", cr0, cr3, cr4);
    panic_finish(f->rbp, f->rip);
}
