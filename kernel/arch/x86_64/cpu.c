#include "cpu.h"
#include "log.h"
#include "string.h"

struct cpu_info boot_cpu;
struct leaf {
    uint32_t a, b, c, d;
};

// Intel SDM vol. 2, CPUID. All queried subleaves use ECX=0.
// EAX/ECX are inputs, EAX/EBX/ECX/EDX are outputs. IF and RSP are unchanged.
static struct leaf cpuid(uint32_t number)
{
    struct leaf r;
    __asm__ volatile("cpuid" : "=a"(r.a), "=b"(r.b), "=c"(r.c), "=d"(r.d) : "a"(number), "c"(0));
    return r;
}

void cpu_detect(void)
{
    struct cpu_info *cpu = &boot_cpu;
    struct leaf basic = cpuid(0);
    memcpy(cpu->vendor, &basic.b, 4);
    memcpy(cpu->vendor + 4, &basic.d, 4);
    memcpy(cpu->vendor + 8, &basic.c, 4);

    if (basic.a >= 1) {
        struct leaf id = cpuid(1);
        unsigned family = (id.a >> 8) & 15;
        cpu->family = family + (family == 15 ? (id.a >> 20) & 255 : 0);
        cpu->model = (id.a >> 4) & 15;
        if (family == 6 || family == 15)
            cpu->model |= (id.a >> 12) & 0xf0;
        cpu->stepping = id.a & 15;
        cpu->pge = id.d & (1u << 13);
        cpu->apic = id.d & (1u << 9);
        cpu->pat = id.d & (1u << 16);
        cpu->tsc = id.d & (1u << 4);
        cpu->sse = id.d & (1u << 25);
        cpu->pcid = id.c & (1u << 17);
        cpu->x2apic = id.c & (1u << 21);
        cpu->tsc_deadline = id.c & (1u << 24);
        cpu->xsave = id.c & (1u << 26);
        cpu->rdrand = id.c & (1u << 30);
    }
    if (basic.a >= 7) {
        struct leaf features = cpuid(7);
        cpu->smep = features.b & (1u << 7);
        cpu->smap = features.b & (1u << 20);
        cpu->umip = features.c & (1u << 2);
    }
    uint32_t max_extended = cpuid(0x80000000).a;
    if (max_extended >= 0x80000001) {
        uint32_t flags = cpuid(0x80000001).d;
        cpu->nx = flags & (1u << 20);
        cpu->page1g = flags & (1u << 26);
        cpu->rdtscp = flags & (1u << 27);
    }
    if (max_extended >= 0x80000007)
        cpu->invariant_tsc = cpuid(0x80000007).d & (1u << 8);

    cpu->physical_bits = max_extended >= 0x80000008 ? cpuid(0x80000008).a & 255 : 36;

    log_message(INFO, "cpu", "%s family=%u model=%u stepping=%u", cpu->vendor, cpu->family,
                cpu->model, cpu->stepping);
    log_message(INFO, "features", "nx=%d x2apic=%d sse=%d xsave=%d rdrand=%d", cpu->nx, cpu->x2apic,
                cpu->sse, cpu->xsave, cpu->rdrand);
    log_message(INFO, "paging", "smep=%d smap=%d umip=%d pcid=%d 1g=%d", cpu->smep, cpu->smap,
                cpu->umip, cpu->pcid, cpu->page1g);
    log_message(INFO, "clock", "tsc=%d invariant=%d rdtscp=%d deadline=%d", cpu->tsc,
                cpu->invariant_tsc, cpu->rdtscp, cpu->tsc_deadline);
}
