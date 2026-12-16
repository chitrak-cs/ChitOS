#include "early.h"
#include "log.h"
#include <stdint.h>

// Panic-time snapshot, not an interrupt frame. Intel SDM Vol. 2, MOV from CR
// and PUSHFQ. No input. RSP is restored, IF remains clear.
void dump_registers(void)
{
    uintptr_t sp, bp, flags, cr0, cr2, cr3, cr4;
    __asm__ volatile("mov %%rsp, %0; mov %%rbp, %1; pushfq; popq %2;"
                     "mov %%cr0, %3; mov %%cr2, %4; mov %%cr3, %5; mov %%cr4, %6"
                     : "=r"(sp), "=r"(bp), "=r"(flags), "=r"(cr0), "=r"(cr2), "=r"(cr3), "=r"(cr4)
                     :
                     : "memory");
    emergency_printf("RIP=%p RSP=%lx RBP=%lx RFLAGS=%lx\r\n"
                     "CR0=%lx CR2=%lx CR3=%lx CR4=%lx\r\n",
                     __builtin_return_address(0), sp, bp, flags, cr0, cr2, cr3, cr4);
}
