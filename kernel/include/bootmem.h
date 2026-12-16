#pragma once
#include <limine.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PAGE_SIZE = 4096, LOW_RESERVED = 1024 * 1024, MAP_LIMIT = 1024 };
typedef struct {
    uint64_t value;
} phys_addr;
typedef struct {
    uintptr_t value;
} virt_addr;

// Limine rev 6. Copy values, never the array of loader-owned pointers.
struct boot_map {
    size_t count;
    virt_addr hhdm;
    struct limine_memmap_entry entries[MAP_LIMIT];
};

bool boot_map_copy(struct boot_map *map, const struct limine_memmap_response *source,
                   virt_addr hhdm);
bool hhdm_virtual(const struct boot_map *map, phys_addr pa, virt_addr *va);
bool hhdm_physical(const struct boot_map *map, virt_addr va, phys_addr *pa);
