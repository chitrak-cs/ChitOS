#include "heap.h"
#include "boot.h"
#include "diag.h"
#include "pmm.h"
#include "slab.h"
#include "vm.h"

// Bootstrap CPU only, IF clear. Small allocations use one-page slabs.
// Keep run descriptors separately so releasing a virtual mapping never
// needs to read metadata from an already unmapped page.
struct run {
    struct run *next;
    unsigned char *base;
    size_t bytes, pages;
    bool mapped;
};
static struct run *runs;
static struct object_cache descriptors;
static struct object_cache classes[8];

static void *direct(phys_addr frame)
{
    virt_addr va;
    KASSERT(hhdm_virtual(&boot.map, frame, &va));
    return (void *)va.value;
}

static void release_direct(void *base, size_t pages)
{
    phys_addr pa;
    KASSERT(hhdm_physical(&boot.map, (virt_addr){(uintptr_t)base}, &pa));
    KASSERT(!free_frames(&physical_memory, pa, pages));
}

void *slab_page_get(enum alloc_flags flags)
{
    // No scheduler or reclaim path yet. Both modes fail immediately on OOM.
    (void)flags;
    phys_addr frame;
    return alloc_frame(&physical_memory, false, &frame) ? NULL : direct(frame);
}

void slab_page_put(void *page)
{
    release_direct(page, 1);
}

static void check_free(int result, const char *name)
{
    if (result == -SLAB_DOUBLE)
        panic("heap double free in %s", name);
    if (result == -SLAB_CORRUPT)
        panic("heap red zone in %s", name);
    if (result)
        panic("invalid or double free in %s", name);
}

void cache_free(struct object_cache *cache, void *ptr)
{
    if (ptr)
        check_free(slab_free(cache, ptr), cache->name);
}

void heap_init(void)
{
    static const char *const names[] = {"km16",  "km32",  "km64",   "km128",
                                        "km256", "km512", "km1024", "km2048"};
    _Static_assert(sizeof(names) / sizeof(names[0]) == sizeof(classes) / sizeof(classes[0]),
                   "size class names");
    KASSERT(!classes[0].size);
    for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i)
        KASSERT(!cache_init(&classes[i], names[i], 16UL << i));
    KASSERT(!cache_init(&descriptors, "heap-run", sizeof(struct run)));
}

static struct object_cache *size_class(size_t bytes)
{
    if (bytes && bytes <= 2048) {
        size_t i = 0;
        while ((16UL << i) < bytes)
            ++i;
        return &classes[i];
    }
    return NULL;
}

const struct object_cache *heap_class(size_t bytes)
{
    return size_class(bytes);
}

static void release_virtual(virt_addr base, size_t mapped, size_t reserved)
{
    // Use the same cleanup for rollback and normal release. Drop each
    // translation before returning its frame to the allocator.
    for (size_t i = 0; i < mapped; ++i) {
        virt_addr va = {base.value + i * PAGE_SIZE};
        struct translation t;
        KASSERT(!vm_translate(va, &t) && t.size == PAGE_SIZE);
        KASSERT(!vm_unmap(va, PAGE_SIZE));
        KASSERT(!free_frames(&physical_memory, t.physical, 1));
    }
    KASSERT(!vm_release(base, reserved));
}

static void *virtual_pages(size_t pages)
{
    virt_addr base;
    if (vm_reserve(pages, PAGE_SIZE, &base))
        return NULL;
    for (size_t i = 0; i < pages; ++i) {
        phys_addr frame;
        if (!alloc_frame(&physical_memory, false, &frame)) {
            virt_addr va = {base.value + i * PAGE_SIZE};
            if (!vm_map(va, frame, PAGE_SIZE, VM_READ | VM_WRITE | VM_GLOBAL))
                continue;
            KASSERT(!free_frames(&physical_memory, frame, 1));
        }
        release_virtual(base, i, pages);
        return NULL;
    }
    return (void *)base.value;
}

static void *allocate_run(size_t bytes, enum alloc_flags flags, bool mapped)
{
    if (!bytes || bytes > SIZE_MAX - 2 * RED_BYTES)
        return NULL;
    size_t pages = (bytes + 2 * RED_BYTES - 1) / PAGE_SIZE + 1;
    if (pages > pmm_stats(&physical_memory).free)
        return NULL;
    struct run *r = cache_alloc(&descriptors, flags);
    if (!r)
        return NULL;
    unsigned char *base;
    if (mapped) {
        base = virtual_pages(pages);
    } else {
        phys_addr frame;
        base =
            alloc_frames(&physical_memory, pages, PAGE_SIZE, false, &frame) ? NULL : direct(frame);
    }
    if (!base) {
        cache_free(&descriptors, r);
        return NULL;
    }
    *r = (struct run){runs, base, bytes, pages, mapped};
    runs = r;
    set_guards(base + RED_BYTES, bytes);
    return base + RED_BYTES;
}

static void release_run(void *ptr, bool mapped)
{
    struct run **link = &runs;
    while (*link && (*link)->base + RED_BYTES != ptr)
        link = &(*link)->next;
    struct run *r = *link;
    if (!r || r->mapped != mapped)
        panic("invalid or double free in %s", mapped ? "vfree" : "kfree");
    if (!guards_intact(ptr, r->bytes))
        panic("heap red zone in %s", mapped ? "vmalloc" : "kmalloc");
    *link = r->next;
    poison(ptr, r->bytes);
    if (mapped)
        release_virtual((virt_addr){(uintptr_t)r->base}, r->pages, r->pages);
    else
        release_direct(r->base, r->pages);
    cache_free(&descriptors, r);
}

void *kmalloc(size_t bytes, enum alloc_flags flags)
{
    struct object_cache *cache = size_class(bytes);
    return cache ? slab_alloc(cache, bytes, flags) : allocate_run(bytes, flags, false);
}

void kfree(void *ptr)
{
    if (!ptr)
        return;
    for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i) {
        int rc = slab_free(&classes[i], ptr);
        if (rc != -SLAB_FOREIGN) {
            check_free(rc, classes[i].name);
            return;
        }
    }
    release_run(ptr, false);
}

void *vmalloc(size_t bytes, enum alloc_flags flags)
{
    return allocate_run(bytes, flags, true);
}

void vfree(void *ptr)
{
    if (ptr)
        release_run(ptr, true);
}
