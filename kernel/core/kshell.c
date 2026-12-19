#include "kshell.h"
#include "acpi.h"
#include "boot.h"
#include "console.h"
#include "cpu.h"
#include "diag.h"
#include "early.h"
#include "input.h"
#include "irq.h"
#include "ktime.h"
#include "log.h"
#include "pmm.h"
#include "string.h"

enum { MINT = 0x5de4be, BLUE = 0x9cb8dd, WHITE = 0xe4edfc, ORANGE = 0xffb776 };

static bool equal(const char *a, const char *b)
{
    size_t n = strlen(a);
    return n == strlen(b) && !memcmp(a, b, n);
}

static bool enabled(const char *args)
{
#ifdef CHITOS_DEBUG
    bool on = true;
#else
    bool on = false;
#endif
    while (*args) {
        while (*args == ' ')
            ++args;
        const char *word = args;
        while (*args && *args != ' ')
            ++args;
        size_t n = args - word;
        if (n == 9 && !memcmp(word, "kshell=on", 9))
            on = true;
        if (n == 10 && !memcmp(word, "kshell=off", 10))
            on = false;
    }
    return on;
}

static void help(void)
{
    console_color(MINT);
    kprintf("Commands\r\n");
    console_color(WHITE);
    kprintf("  help           Show this list\r\n"
            "  mem            Physical memory usage\r\n"
            "  irq            Interrupt routes and input counters\r\n"
            "  cpu            Processor and features\r\n"
            "  acpi           Firmware tables and timers\r\n"
            "  ticks          Uptime and timer interrupts\r\n"
            "  log            Replay recent kernel output\r\n"
            "  ktest <name>   Run a kernel test\r\n");
    console_color(ORANGE);
    kprintf("  panic          Stop with a diagnostic trace\r\n"
            "  reboot         Reset the guest via i8042\r\n");
    console_color(WHITE);
}

static void interrupts(void)
{
    struct irq_totals t = irq_totals();
    struct input_stats counts = input_stats();
    kprintf("GSI   Vector   Mode    State    Calls   Owner\r\n");
    struct irq_stats s;
    for (size_t i = 0; irq_at(i, &s); ++i) {
        if (!s.name && !s.calls && !s.stray)
            continue;
        kprintf("%-5u 0x%02x     %-7s %-8s %-7lu %s\r\n", s.gsi, (unsigned)s.vector,
                s.level ? "level" : "edge", s.masked ? "masked" : "active", s.calls,
                s.name ? s.name : "-");
    }
    kprintf("Input serial=%lu keys=%lu lost=%lu\r\n", counts.serial, counts.keys, counts.lost);
    kprintf("APIC eoi=%lu spurious=%lu errors=%lu\r\n", t.eois, t.spurious, t.errors);
}

static void execute(char *command)
{
    while (*command == ' ')
        ++command;
    size_t n = strlen(command);
    while (n && command[n - 1] == ' ')
        command[--n] = 0;
    if (!n)
        return;
    if (equal(command, "help")) {
        help();
    } else if (equal(command, "mem")) {
        bool saved = irq_save();
        struct frame_stats s = pmm_stats(&physical_memory);
        irq_restore(saved);
        kprintf("Memory total=%zu KiB used=%zu KiB free=%zu KiB\r\n", s.total * 4,
                (s.total - s.free) * 4, s.free * 4);
    } else if (equal(command, "irq")) {
        interrupts();
    } else if (equal(command, "cpu")) {
        const struct cpu_info *c = &boot_cpu;
        kprintf("CPU %s family=%u model=%u stepping=%u\r\n", c->vendor, c->family, c->model,
                c->stepping);
        kprintf("BSP APIC=%u detected=%zu NX=%d x2APIC=%d invariant TSC=%d\r\n", boot.bsp_lapic_id,
                boot.cpu_count, c->nx, c->x2apic, c->invariant_tsc);
    } else if (equal(command, "acpi")) {
        const struct acpi_info *a = acpi_platform();
        kprintf("ACPI %s tables=%zu CPUs=%zu IOAPIC=%zu\r\n", a->revision >= 2 ? "XSDT" : "RSDT",
                a->count, a->madt.enabled, a->madt.io_count);
        kprintf("LAPIC=0x%lx HPET=0x%lx MCFG=%zu SCI=%u\r\n", a->madt.lapic, a->hpet.base.address,
                a->window_count, (unsigned)a->fadt.sci);
    } else if (equal(command, "ticks")) {
        kprintf("Time ticks=%lu uptime_ms=%lu\r\n", timer_ticks(), uptime_ms());
    } else if (equal(command, "log")) {
        log_replay();
    } else if (equal(command, "ktest")) {
        kprintf("Usage: ktest <name>\r\n");
    } else if (n > 6 && !memcmp(command, "ktest ", 6)) {
        const char *name = command + 6;
        while (*name == ' ')
            ++name;
        ktest_shell(name);
    } else if (equal(command, "panic")) {
        panic("kshell panic requested");
    } else if (equal(command, "reboot")) {
        if (keyboard_ready()) {
            kprintf("Rebooting via i8042\r\n");
            keyboard_reset_system();
            kprintf("Reset timed out\r\n");
        } else {
            kprintf("Reboot unavailable without i8042\r\n");
        }
    } else {
        kprintf("Unknown command '%s'. Try help.\r\n", command);
    }
}

static void prompt(void)
{
    console_color(MINT);
    kprintf("chitos> ");
    console_color(WHITE);
}

void kshell_start(const char *cmdline)
{
    if (!enabled(cmdline))
        return;
    input_init();
    console_clear();
    console_color(MINT);
    kprintf("ChitOS    /    KERNEL SHELL                              M10\r\n");
    console_color(BLUE);
    kprintf("x86-64    /    %s    /    build %s\r\n\r\n",
            keyboard_ready() ? "COM1 + PS/2" : "COM1 only", CHITOS_BUILD_ID);
    console_color(WHITE);
    kprintf("Type help for commands.  Ctrl+C cancels the current line.\r\n\r\n");
    serial_write("CHITOS-M10-SHELL-OK\r\n");
    prompt();
    char line[64];
    size_t used = 0;
    bool discard = false, cr = false;
    for (;;) {
        struct input_event event = input_wait();
        if (event.kind == INPUT_LOST) {
            discard = true;
            cr = false;
            continue;
        }
        char c = event.text;
        if (!c)
            continue;
        bool paired = cr && event.kind == SERIAL_BYTE && c == '\n';
        cr = event.kind == SERIAL_BYTE && c == '\r';
        if (paired)
            continue;
        if (c == '\r' || c == '\n' || c == 3 || c == 21) {
            line[used] = 0;
            kprintf("\r\n");
            if (discard)
                kprintf("Line discarded: too long or input lost\r\n");
            else if (c != 3 && c != 21)
                execute(line);
            used = 0;
            discard = false;
            prompt();
        } else if (!discard && (c == '\b' || c == 127)) {
            if (used) {
                --used;
                kprintf("\b \b");
            }
        } else if (!discard && c >= 32 && c < 127) {
            if (used == sizeof(line) - 1) {
                discard = true;
                continue;
            }
            line[used++] = c;
            kprintf("%c", c);
        }
    }
}
