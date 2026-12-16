#include "pmm.h"
#include "string.h"
#ifdef CHITOS_DEBUG
#include "diag.h"
#endif

// Two bits per frame distinguish an allocation head from a continuation.
// This catches partial and merged frees without a second metadata allocation.
enum { FREE = 0, HEAD = 1, TAIL = 2, PER_BYTE = 4 };

static unsigned state(const struct frame_pool *pool, size_t index)
{
    return (pool->bits[index / PER_BYTE] >> (2 * (index % PER_BYTE))) & 3;
}

static void mark(struct frame_pool *pool, size_t start, size_t count, bool allocate)
{
    for (size_t i = start; i < start + count; i++) {
        unsigned shift = 2 * (i % PER_BYTE);
        unsigned value = allocate ? (i == start ? HEAD : TAIL) : FREE;
        uint8_t *byte = &pool->bits[i / PER_BYTE];
        *byte = (uint8_t)((*byte & ~(3u << shift)) | (value << shift));
    }
}

int pmm_init(struct frame_pool *pool, const struct boot_map *map)
{
    *pool = (struct frame_pool){.map = map};
    size_t pages = 0;
    for (size_t i = 0; i < map->count; ++i) {
        const struct limine_memmap_entry *e = &map->entries[i];
        uint64_t end = e->base + e->length;
        if (e->type != LIMINE_MEMMAP_USABLE || end <= LOW_RESERVED)
            continue;
        uint64_t base = e->base < LOW_RESERVED ? LOW_RESERVED : e->base;
        size_t npages = (end - base) / PAGE_SIZE;
        struct frame_span *next = &pool->spans[pool->nspans];
        if (pool->nspans && next[-1].base.value + next[-1].npages * PAGE_SIZE == base) {
            next[-1].npages += npages;
        } else {
            *next = (struct frame_span){{base}, 0, npages};
            ++pool->nspans;
        }
        pages += npages;
    }

    // Size for all candidates, then remove the bitmap pages from the spans.
    // Neither reserved holes nor the bitmap itself can be passed to free_frames.
    const size_t per_page = PAGE_SIZE * PER_BYTE;
    size_t metadata = (pages + per_page - 1) / per_page;
    if (pages <= metadata)
        return -PMM_ENOMEM;
    size_t index = 0;
    for (size_t i = 0; i < pool->nspans; ++i) {
        struct frame_span *span = &pool->spans[i];
        if (!pool->bits && span->npages >= metadata) {
            virt_addr va;
            if (!hhdm_virtual(map, span->base, &va))
                return -PMM_EINVAL;
            pool->stats.bitmap = span->base;
            pool->stats.bitmap_pages = metadata;
            pool->bits = (uint8_t *)va.value;
            span->base.value += metadata * PAGE_SIZE;
            span->npages -= metadata;
        }
        span->index = index;
        index += span->npages;
    }
    if (!pool->bits)
        return -PMM_ENOMEM;
    memset(pool->bits, 0, metadata * PAGE_SIZE);
    pool->stats.total = pool->stats.free = index;
    return 0;
}

struct frame_stats pmm_stats(const struct frame_pool *pool)
{
    return pool->stats;
}

int alloc_frames(struct frame_pool *pool, size_t npages, size_t alignment, bool zero,
                 phys_addr *out)
{
    if (!out || !npages || !alignment || (alignment & (alignment - 1)))
        return -PMM_EINVAL;
    if (npages > pool->stats.free)
        return -PMM_ENOMEM;

    // hint is a lower bound on the first free bit. Never skip an alignment gap
    // permanently. Work in page numbers so even the largest alignment is safe.
    size_t mask = alignment < PAGE_SIZE ? 0 : alignment / PAGE_SIZE - 1;
    for (size_t i = 0; i < pool->nspans; ++i) {
        const struct frame_span *span = &pool->spans[i];
        size_t first = span->base.value / PAGE_SIZE;
        size_t end = first + span->npages;
        size_t page = first + (pool->hint > span->index ? pool->hint - span->index : 0);
        while (page < end) {
            page = (page + mask) & ~mask;
            if (page >= end || npages > end - page)
                break;
            size_t bit = span->index + (page - first);
            size_t run = 0;
            while (run < npages && state(pool, bit + run) == FREE)
                ++run;
            if (run < npages) {
                page += run + 1;
                continue;
            }
            phys_addr result = {page * PAGE_SIZE};
            if (zero) {
                virt_addr va;
                if (!hhdm_virtual(pool->map, result, &va))
                    return -PMM_EINVAL;
                memset((void *)va.value, 0, npages * PAGE_SIZE);
            }
            mark(pool, bit, npages, true);
            pool->stats.free -= npages;
            while (pool->hint < pool->stats.total && state(pool, pool->hint) != FREE)
                ++pool->hint;
            *out = result;
            return 0;
        }
    }
    return -PMM_ENOMEM;
}

int free_frames(struct frame_pool *pool, phys_addr base, size_t npages)
{
    if (!npages || base.value % PAGE_SIZE)
        return -PMM_EINVAL;
    for (size_t i = 0; i < pool->nspans; ++i) {
        const struct frame_span *span = &pool->spans[i];
        if (base.value < span->base.value)
            break;
        size_t page = (base.value - span->base.value) / PAGE_SIZE;
        if (page >= span->npages)
            continue;
        if (npages > span->npages - page)
            return -PMM_EINVAL;
        size_t bit = span->index + page;
        if (state(pool, bit) == FREE) {
#ifdef CHITOS_DEBUG
            panic("PMM double free at 0x%lx", base.value);
#else
            return -PMM_EALREADY;
#endif
        }
        if (state(pool, bit) != HEAD ||
            (bit + npages < pool->stats.total && state(pool, bit + npages) == TAIL))
            return -PMM_EINVAL;
        for (size_t j = 1; j < npages; ++j)
            if (state(pool, bit + j) != TAIL)
                return -PMM_EINVAL;
        mark(pool, bit, npages, false);
        pool->stats.free += npages;
        if (bit < pool->hint)
            pool->hint = bit;
        return 0;
    }
    return -PMM_EINVAL;
}
