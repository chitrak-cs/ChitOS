#pragma once
#include <stddef.h>
#include <stdint.h>

// Boot CPU only with interrupts disabled. Neither mode sleeps in M6.
enum alloc_flags { KM_SLEEP, KM_ATOMIC };
struct slab_page;
struct cache_stats {
    size_t pages, live, peak, allocations, frees, failures;
};
struct object_cache {
    const char *name;
    size_t size, stride, capacity;
    struct slab_page *pages;
    struct cache_stats stats;
};

void heap_init(void);
void *kmalloc(size_t bytes, enum alloc_flags flags);
void kfree(void *ptr);
void *vmalloc(size_t bytes, enum alloc_flags flags);
void vfree(void *ptr);
const struct object_cache *heap_class(size_t bytes);

// Caller owns the descriptor and name until every object has been released.
int cache_init(struct object_cache *cache, const char *name, size_t bytes);
void *cache_alloc(struct object_cache *cache, enum alloc_flags flags);
void cache_free(struct object_cache *cache, void *ptr);
