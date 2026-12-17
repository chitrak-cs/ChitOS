#include "slab.h"
#include "bootmem.h"
#include "string.h"

// Slot lengths live outside all payloads. A zero length means free. Even
// the smallest class cannot fit more than PAGE_SIZE / 16 slots per page.
struct slab_page {
    struct slab_page *next;
    size_t live;
    uint16_t lengths[PAGE_SIZE / 16];
    _Alignas(16) unsigned char slots[];
};
_Static_assert(sizeof(struct slab_page) + 2048 + 2 * RED_BYTES <= PAGE_SIZE, "largest class");

void set_guards(unsigned char *p, size_t bytes)
{
#ifdef CHITOS_DEBUG
    memset(p - RED_BYTES, 0xca, RED_BYTES);
    memset(p + bytes, 0xfe, RED_BYTES);
#else
    (void)p;
    (void)bytes;
#endif
}

bool guards_intact(const unsigned char *p, size_t bytes)
{
#ifdef CHITOS_DEBUG
    for (size_t i = 0; i < RED_BYTES; i++)
        if ((p - RED_BYTES)[i] != 0xca || p[bytes + i] != 0xfe)
            return false;
#else
    (void)p;
    (void)bytes;
#endif
    return true;
}

void poison(unsigned char *p, size_t bytes)
{
#ifdef CHITOS_DEBUG
    memset(p, 0xdd, bytes);
#else
    (void)p;
    (void)bytes;
#endif
}

int cache_init(struct object_cache *cache, const char *name, size_t bytes)
{
    if (!cache || !name || !*name || !bytes || bytes > 2048)
        return -SLAB_INVALID;
    size_t stride = ((bytes + 15) & ~15UL) + 2 * RED_BYTES;
    *cache = (struct object_cache){.name = name,
                                   .size = bytes,
                                   .stride = stride,
                                   .capacity = (PAGE_SIZE - sizeof(struct slab_page)) / stride};
    return 0;
}

void *slab_alloc(struct object_cache *cache, size_t bytes, enum alloc_flags flags)
{
    if (!bytes || bytes > cache->size || (flags != KM_SLEEP && flags != KM_ATOMIC))
        return NULL;
    struct slab_page *page = cache->pages;
    while (page && page->live == cache->capacity)
        page = page->next;
    if (!page) {
        page = slab_page_get(flags);
        if (!page) {
            cache->stats.failures++;
            return NULL;
        }
        memset(page, 0, sizeof(*page));
        page->next = cache->pages;
        cache->pages = page;
        cache->stats.pages++;
    }
    size_t index = 0;
    while (page->lengths[index])
        index++;
    page->lengths[index] = (uint16_t)bytes;
    page->live++;
    cache->stats.allocations++;
    if (++cache->stats.live > cache->stats.peak)
        cache->stats.peak = cache->stats.live;
    unsigned char *ptr = page->slots + index * cache->stride + RED_BYTES;
    set_guards(ptr, bytes);
    return ptr;
}

void *cache_alloc(struct object_cache *cache, enum alloc_flags flags)
{
    return slab_alloc(cache, cache->size, flags);
}

int slab_free(struct object_cache *cache, void *ptr)
{
    // Find the owning page before inspecting metadata. Never dereference an
    // arbitrary pointer or a page which has already gone back to the PMM.
    uintptr_t base = (uintptr_t)ptr & ~(PAGE_SIZE - 1UL);
    struct slab_page **link = &cache->pages;
    while (*link && (uintptr_t)*link != base)
        link = &(*link)->next;
    if (!*link)
        return -SLAB_FOREIGN;
    struct slab_page *page = *link;
    uintptr_t offset = (uintptr_t)ptr - (uintptr_t)(page->slots + RED_BYTES);
    if (offset >= cache->capacity * cache->stride || offset % cache->stride)
        return -SLAB_INVALID;
    size_t index = offset / cache->stride;
    size_t length = page->lengths[index];
    if (!length)
        return -SLAB_DOUBLE;
    if (length > cache->size || !guards_intact(ptr, length))
        return -SLAB_CORRUPT;
    poison(ptr, cache->size);
    page->lengths[index] = 0;
    cache->stats.live--;
    cache->stats.frees++;
    if (!--page->live) {
        *link = page->next;
        cache->stats.pages--;
        slab_page_put(page);
    }
    return 0;
}
