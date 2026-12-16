#include "console.h"
#include "diag.h"
#include "early.h"
#include "log.h"
#include "vm.h"

struct symbol {
    uintptr_t address;
    const char *name;
};
extern const struct symbol __ksym_start[], __ksym_end[];
extern const char __text_start[], __text_end[];
static uintptr_t stack_top;
static bool panicking;

void panic_init(uintptr_t top)
{
    stack_top = top;
}

static const struct symbol *resolve(uintptr_t pc)
{
    const struct symbol *lo = __ksym_start, *hi = __ksym_end;
    if (pc < (uintptr_t)__text_start || pc >= (uintptr_t)__text_end)
        return NULL;
    while (lo < hi) {
        const struct symbol *mid = lo + (hi - lo) / 2;
        if (mid->address <= pc)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo == __ksym_start ? NULL : lo - 1;
}

// Both the loader and guarded bootstrap stacks have a 64 KiB trace bound.
// Walk toward the entry frame only, never follow a backward or unaligned link.
static void trace(uintptr_t fp, uintptr_t fault_pc)
{
    emergency_printf("Backtrace:\r\n");
    unsigned number = 0;
    if (fault_pc) {
        emergency_printf("  #0 %p ", (void *)fault_pc);
        print_symbol(fault_pc);
        emergency_printf("\r\n");
        number++;
    }
    for (unsigned i = number; i < 24 && fp >= stack_top - STACK_BYTES && fp < stack_top &&
                              !(fp & 7) && stack_top - fp >= 16;
         ++i) {
        const uintptr_t *frame = (const uintptr_t *)fp;
        uintptr_t pc = frame[1];
        if (!pc)
            break;
        const struct symbol *sym = resolve(pc - 1);
        if (sym)
            emergency_printf("  #%u %p %s+0x%lx\r\n", i, (void *)pc, sym->name, pc - sym->address);
        else
            emergency_printf("  #%u %p\r\n", i, (void *)pc);
        if (frame[0] <= fp)
            break;
        fp = frame[0];
    }
}

void print_symbol(uintptr_t pc)
{
    const struct symbol *sym = resolve(pc);
    if (sym)
        emergency_printf("%s+0x%lx", sym->name, pc - sym->address);
    else
        emergency_printf("<unknown>");
}

void panic_begin(void)
{
    disable_interrupts();
    if (__atomic_test_and_set(&panicking, __ATOMIC_RELAXED)) {
        debug_write("CHITOS-PANIC re-entry\n");
        halt();
    }
    console_color(0xff937a);
    emergency_printf("\r\nCHITOS-PANIC ");
}

_Noreturn void panic(const char *fmt, ...)
{
    panic_begin();
    va_list ap;
    va_start(ap, fmt);
    emergency_vprintf(fmt, ap);
    va_end(ap);
    emergency_printf("\r\n");
    dump_registers();
    panic_finish((uintptr_t)__builtin_frame_address(0), 0);
}

_Noreturn void panic_finish(uintptr_t frame, uintptr_t fault_pc)
{
    trace(frame, fault_pc);
    if (running_test) {
        emergency_printf("KTEST %s FAIL panic\r\nKTEST-SUMMARY passed=0 failed=1\r\n",
                         running_test->name);
        test_exit(0x11);
    }
    halt();
}
