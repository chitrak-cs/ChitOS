#include "diag.h"
#include "interrupt.h"
#include "log.h"
#include "vm.h"

// Intel SDM vol. 2: UD2, DIV, INT3, MOV. Use explicit instructions so the
// compiler cannot optimize away an invalid C expression. All tests enter
// from CPL0 with IF clear. Fatal cases must stop before the test returns.
KTEST(ud_selftest, "x86", true)
{
    __asm__ volatile("ud2");
}

KTEST(de_selftest, "x86", true)
{
    // Unsigned EDX:EAX = 1, ECX = 0.
    unsigned lo = 1, hi = 0;
    __asm__ volatile("divl %%ecx" : "+a"(lo), "+d"(hi) : "c"(0) : "cc");
}

KTEST(pf_selftest, "x86", true)
{
    // The kernel page tables leave this lower-half page absent.
    uintptr_t address = 0x1000ul;
    __asm__ volatile("movq (%%rax), %%rax" : "+a"(address) : : "memory");
}

KTEST(gp_selftest, "x86", true)
{
    // Bit 48 set while bit 47 is clear with four-level paging.
    uintptr_t address = 1ul << 48;
    __asm__ volatile("movq (%%rax), %%rax" : "+a"(address) : : "memory");
}

KTEST(selector_selftest, "x86", true)
{
    // First selector beyond our seven-entry GDT, to exercise a nonzero error.
    __asm__ volatile("movw %%ax, %%ds" : : "a"(0x38) : "memory");
}

static unsigned breakpoints;

static void breakpoint(const struct interrupt_frame *f)
{
    uintptr_t flags;
    __asm__ volatile("pushfq; popq %0" : "=r"(flags));
    KASSERT(f->vector == 3 && !f->error && f->cs == KERNEL_CS && f->ss == KERNEL_DS);
    KASSERT(!(flags & 0x600) && (f->rflags & 0x600) == 0x400);
    KASSERT(f->rax == 0x123456789abcdef0ul && f->r10 == 0x1122334455667788ul);
    KASSERT(f->rsp == f->rdx && f->rip == f->rcx);
    ++breakpoints;
    emergency_printf("#BP vector=3 error=0x0 RIP=%p ", (void *)f->rip);
    print_symbol(f->rip);
    emergency_printf("\r\n");
}

KTEST(bp_selftest, "x86", false)
{
    breakpoints = 0;
    interrupt_set_handler(3, breakpoint);
    // Deliberately enter with DF set. C must run with DF clear and IRETQ
    // must restore it. Capture the resumed flags and restore ABI state
    // before returning to C. RDX and RCX hold expected RSP and return RIP.
    uintptr_t cookie = 0x123456789abcdef0ul, flags, high;
    __asm__ volatile("movabs $0x1122334455667788, %%r10; mov %%rsp, %%rdx;"
                     "leaq 1f(%%rip), %%rcx; std; int3; 1: pushfq; popq %1; cld;"
                     "mov %%r10, %2"
                     : "+a"(cookie), "=r"(flags), "=r"(high)
                     :
                     : "r10", "rdx", "rcx", "memory", "cc");
    interrupt_set_handler(3, NULL);
    KASSERT(breakpoints == 1 && (flags & 0x600) == 0x400);
    KASSERT(cookie == 0x123456789abcdef0ul && high == 0x1122334455667788ul);
    kprintf("#BP resumed after IRETQ with flags and registers intact\r\n");
}

KTEST(text_selftest, "vm", true)
{
    // Write to the first byte of the executable segment with CR0.WP set.
    __asm__ volatile("movb $0,(%0)" : : "r"(IMAGE_BASE) : "memory");
}

// If NX is broken, RET returns to the caller and the expected-panic case fails.
static uint8_t nx_target = 0xc3;
__attribute__((noinline)) static void fetch_data(void)
{
    __asm__ volatile("call *%0" : : "r"(&nx_target) : "memory");
}

KTEST(nx_selftest, "vm", true)
{
    kprintf("NX target=%p\r\n", (void *)&nx_target);
    fetch_data();
}

KTEST(guard_selftest, "vm", true)
{
    uintptr_t address = kernel_stacks[0].guard.value;
    __asm__ volatile("movq (%0),%%rax" : : "r"(address) : "rax", "memory");
}

KTEST(df_selftest, "vm", true)
{
    // IF clear. Move RSP to the aligned bottom of the active stack, preserving
    // RBP for diagnostics. PUSH crosses the guard. Delivery of #PF also needs
    // that page, forcing #DF on IST1. No return, no stack use between steps.
    uintptr_t bottom = kernel_stacks[0].guard.value + PAGE_SIZE;
    __asm__ volatile("movq %0,%%rsp; pushq $0; ud2" : : "r"(bottom) : "memory");
    __builtin_unreachable();
}
