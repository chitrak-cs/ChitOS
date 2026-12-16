#include "diag.h"
#include "interrupt.h"
#include "log.h"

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
    // The Limine rev 6 entry mappings leave this lower-half page absent.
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
