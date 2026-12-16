#pragma once
#include "bootmem.h"

enum { PMM_ENOMEM = 12, PMM_EINVAL = 22, PMM_EALREADY = 114 };

struct frame_stats {
    size_t total, free, bitmap_pages;
    phys_addr bitmap;
};

// Indexed only over usable frames. Each span is physically contiguous.
struct frame_span {
    phys_addr base;
    size_t index, npages;
};

// Bootstrap CPU only, interrupts disabled. The copied map must outlive the pool.
struct frame_pool {
    const struct boot_map *map;
    struct frame_stats stats;
    uint8_t *bits;
    size_t nspans, hint;
    struct frame_span spans[MAP_LIMIT];
};

int pmm_init(struct frame_pool *pool, const struct boot_map *map);
struct frame_stats pmm_stats(const struct frame_pool *pool);
int alloc_frames(struct frame_pool *pool, size_t npages, size_t alignment, bool zero,
                 phys_addr *out);
static inline int alloc_frame(struct frame_pool *pool, bool zero, phys_addr *out)
{
    return alloc_frames(pool, 1, PAGE_SIZE, zero, out);
}
int free_frames(struct frame_pool *pool, phys_addr base, size_t npages);

extern struct frame_pool physical_memory;
