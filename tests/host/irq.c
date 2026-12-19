#include "apic.h"
#include "cpu.h"
#include "diag.h"
#include "io.h"
#include "vm.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct acpi_madt m;
static struct irq_layout layout;
static unsigned counts[16];

static bool build(void)
{
    memset(&layout, 0, sizeof(layout));
    return irq_routes(&layout, &m, counts);
}

static void routing(void)
{
    assert(!build());
    m.io_count = 2;
    m.io[1].gsi_base = 32;
    counts[0] = counts[1] = 24;
    m.override_count = 2;
    m.overrides[0] = (struct acpi_override){0, 0, 2, 0};
    m.overrides[1] = (struct acpi_override){0, 9, 37, 15};
    m.nmi_count = 1;
    m.nmis[0].gsi = 7;
    assert(build() && layout.count == 48);
    assert(layout.valid[0] && layout.isa[0] == 2 && !layout.valid[2]);
    assert(layout.valid[4] && layout.isa[4] == 4 && layout.pins[7].reserved && !layout.valid[7]);
    assert(layout.isa[9] == 37 && irq_index(&layout, 30) == -1);
    assert(irq_index(&layout, 37) == 29 && layout.pins[29].controller == 1 &&
           layout.pins[29].pin == 5);
    for (unsigned bits = 0; bits < 32; ++bits) {
        m.overrides[1].flags = bits;
        bool valid = bits < 16 && (bits & 3) != 2 && (bits >> 2) != 2;
        assert(build() == valid);
        if (valid) {
            assert(!!(layout.pins[29].mode & APIC_LOW) == ((bits & 3) == 3));
            assert(!!(layout.pins[29].mode & APIC_LEVEL) == ((bits >> 2) == 3));
        }
    }
    m.overrides[1].flags = 0;
    m.overrides[1].gsi = 7;
    assert(!build());
    m.overrides[1].gsi = 2;
    assert(!build());
    m.overrides[1].gsi = 24;
    assert(!build());
    m.overrides[1].gsi = 9;
    m.overrides[1].irq = 0;
    assert(!build());
    m.override_count = 0;
    m.io[1].gsi_base = 23;
    assert(!build());
    m.io[1].gsi_base = UINT32_MAX - 22;
    assert(!build());
    m.io[1].gsi_base = UINT32_MAX - 23;
    assert(build() && irq_index(&layout, UINT32_MAX) == 47);
    m.io[1].gsi_base = 128;
    counts[0] = 120;
    counts[1] = 72;
    assert(build() && layout.count == IRQ_LIMIT - IRQ_FIRST);
    counts[1]++;
    assert(!build());
    counts[1] = 1;
    counts[0]++;
    assert(!build());
    counts[0] = 0;
    assert(!build());
}

// Exercise the kernel's x2APIC path without any privileged host instructions.
struct cpu_info boot_cpu = {.apic = true, .x2apic = true};
static uint64_t msrs[0x840];
static unsigned eois;

uint64_t read_msr(unsigned reg)
{
    assert(reg == 0x1b || (reg >= 0x800 && reg < 0x840 && (msrs[0x1b] & 0x400)));
    return msrs[reg];
}

void write_msr(unsigned reg, uint64_t value)
{
    if (reg == 0x1b)
        assert(msrs[reg] == 0xfee00900 && value == 0xfee00d00);
    else
        assert(reg >= 0x800 && reg < 0x840 && (msrs[0x1b] & 0x400) && value <= UINT32_MAX);
    if (reg == 0x80b) {
        assert(!value);
        ++eois;
    }
    msrs[reg] = value;
}

int map_mmio(phys_addr base, size_t bytes, virt_addr *out)
{
    (void)base;
    (void)bytes;
    (void)out;
    abort();
}

_Noreturn void panic(const char *fmt, ...)
{
    (void)fmt;
    abort();
}

static void x2apic(void)
{
    msrs[0x1b] = 0xfee00900;
    msrs[0x802] = 0x1234;
    msrs[0x803] = 0x60014;
    assert(lapic_start(0xfee00000) == 0x1234);
    assert(msrs[0x80f] == 0x1ff && msrs[0x837] == 0xfe);
    assert(msrs[0x82f] == APIC_MASK);
    for (unsigned reg = 0x832; reg <= 0x836; reg++)
        assert(msrs[reg] == APIC_MASK);
    for (unsigned v = 0; v < 256; v++) {
        unsigned slot = v >> 5;
        uint32_t mask = 1u << (v & 31);
        msrs[0x810 + slot] = mask;
        assert(lapic_in_service(v) && !lapic_pending(v));
        msrs[0x810 + slot] = 0;
        msrs[0x820 + slot] = mask;
        assert(!lapic_in_service(v) && lapic_pending(v));
        msrs[0x820 + slot] = 0;
    }
    lapic_measure_start();
    assert(msrs[0x83e] == 3 && msrs[0x838] == UINT32_MAX);
    msrs[0x839] = UINT32_MAX - 123;
    assert(lapic_measure_stop() == 123 && !msrs[0x838]);
    lapic_periodic(62500);
    assert(msrs[0x838] == 62500 && msrs[0x832] == 0x200f0);
    lapic_timer_mask(true);
    assert(msrs[0x832] == 0x300f0);
    lapic_timer_mask(false);
    assert(msrs[0x832] == 0x200f0);
    lapic_eoi();
    assert(eois == 1);
    assert(lapic_start(0xfee00000) == 0x1234);
}

int main(void)
{
    routing();
    x2apic();
    puts("PASS  IRQ overrides, NMI reservations, sparse and invalid ranges, mock x2APIC MSRs");
}
