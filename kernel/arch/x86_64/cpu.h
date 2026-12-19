#pragma once
#include <stdbool.h>
#include <stdint.h>

struct cpu_info {
    char vendor[13];
    unsigned family, model, stepping;
    unsigned physical_bits;
    bool apic, pat, pge, nx, x2apic, tsc, invariant_tsc, rdtscp, tsc_deadline;
    bool sse, xsave, smep, smap, umip, pcid, page1g, rdrand;
};

// Written once by the bootstrap processor. M12 will need per-CPU discovery.
extern struct cpu_info boot_cpu;
void cpu_detect(void);
