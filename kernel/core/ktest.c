#include "diag.h"
#include "early.h"
#include "log.h"
#include "string.h"

extern const struct ktest __ktest_start[], __ktest_end[];
const struct ktest *running_test;

KTEST(console_selftest, "diagnostics", false)
{
    KASSERT(running_test && !running_test->expects_panic);
    BUG_ON(1 + 1 != 2);
}

KTEST(panic_selftest, "diagnostics", true)
{
    panic("intentional panic_selftest");
}

#ifdef CHITOS_UBSAN
KTEST(ubsan_selftest, "diagnostics", true)
{
    volatile int value = 2147483647;
    value += 1;
}
#endif

static void run_test(const struct ktest *test)
{
    running_test = test;
    log_message(INFO, test->subsystem, "running %s", test->name);
    // Each test starts with IF clear. IRQ tests opt back in.
    disable_interrupts();
    test->run();
    if (test->expects_panic) {
        kprintf("KTEST %s FAIL returned\r\nKTEST-SUMMARY passed=0 failed=1\r\n", test->name);
        test_exit(0x11);
    }
    kprintf("KTEST %s PASS\r\nKTEST-SUMMARY passed=1 failed=0\r\n", test->name);
}

void ktest_shell(const char *name)
{
    size_t len = strlen(name);
    for (const struct ktest *test = __ktest_start; test < __ktest_end; test++) {
        if (strlen(test->name) != len || memcmp(name, test->name, len))
            continue;
        if (strlen(test->subsystem) == 3 && !memcmp(test->subsystem, "irq", 3)) {
            kprintf("KTEST %s needs a fresh boot before COM1 and PS/2 ownership\r\n", name);
            return;
        }
        run_test(test);
        disable_interrupts();
        running_test = NULL;
        irq_restore(true);
        return;
    }
    kprintf("Unknown kernel test '%s'\r\n", name);
}

void ktest_select(const char *cmdline)
{
    if (!cmdline)
        return;
    while (*cmdline) {
        while (*cmdline == ' ')
            ++cmdline;
        const char *token = cmdline;
        while (*cmdline && *cmdline != ' ')
            ++cmdline;
        size_t len = (size_t)(cmdline - token);
        if (len < 6 || memcmp(token, "ktest=", 6))
            continue;
        token += 6;
        len -= 6;
        for (const struct ktest *test = __ktest_start; test < __ktest_end; test++) {
            if (strlen(test->name) != len || memcmp(token, test->name, len))
                continue;
            run_test(test);
            test_exit(0x10);
        }
        kprintf("KTEST unknown FAIL no match\r\nKTEST-SUMMARY passed=0 failed=1\r\n");
        test_exit(0x11);
    }
}
