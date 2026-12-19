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
            running_test = test;
            log_message(INFO, test->subsystem, "running %s", test->name);
            // Each test starts with IF clear. IRQ tests opt back in.
            disable_interrupts();
            test->run();
            if (test->expects_panic) {
                kprintf("KTEST %s FAIL returned\r\nKTEST-SUMMARY passed=0 failed=1\r\n",
                        test->name);
                test_exit(0x11);
            }
            kprintf("KTEST %s PASS\r\nKTEST-SUMMARY passed=1 failed=0\r\n", test->name);
            test_exit(0x10);
        }
        kprintf("KTEST unknown FAIL no match\r\nKTEST-SUMMARY passed=0 failed=1\r\n");
        test_exit(0x11);
    }
}
