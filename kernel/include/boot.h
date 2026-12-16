#pragma once
#include "bootmem.h"

// Immutable after early boot. No loader-owned strings or response pointers.
struct boot_data {
    struct boot_map map;
    phys_addr kernel, framebuffer, rsdp;
    bool has_rsdp;
    size_t cpu_count, module_count;
    uint32_t bsp_lapic_id, mp_flags;
    struct {
        uint32_t processor_id, lapic_id;
    } cpus[256];
    struct {
        phys_addr base;
        size_t size;
        char path[256], args[256];
    } modules[32];
};

extern struct boot_data boot;
void memory_init(const struct limine_memmap_response *source, virt_addr offset,
                 const struct limine_executable_address_response *image,
                 const struct limine_framebuffer *display, const struct limine_rsdp_response *rsdp,
                 const struct limine_mp_response *mp, const struct limine_module_response *modules);
