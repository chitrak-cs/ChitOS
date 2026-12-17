#include "diag.h"
#include "heap.h"
#include "log.h"
#include "pmm.h"
#include "vm.h"

struct sample {
    unsigned char *ptr;
    size_t size;
    uint64_t pattern;
    bool mapped;
};

static uint32_t draw(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

// Check the entire payload, including odd-sized tails. Use aligned words
// for most bytes so a large stress run is practical under software emulation.
static void pattern(struct sample *s, bool verify)
{
    volatile uint64_t *words = (volatile uint64_t *)(uintptr_t)s->ptr;
    size_t n = s->size / sizeof(uint64_t);
    for (size_t i = 0; i < n; i++) {
        uint64_t value = s->pattern ^ i;
        if (verify)
            KASSERT(words[i] == value);
        else
            words[i] = value;
    }
    for (size_t i = n * sizeof(uint64_t); i < s->size; i++) {
        unsigned char value = (unsigned char)(s->pattern ^ i);
        if (verify)
            KASSERT(s->ptr[i] == value);
        else
            s->ptr[i] = value;
    }
}

static void discard(struct sample *s)
{
    pattern(s, true);
    if (s->mapped)
        vfree(s->ptr);
    else
        kfree(s->ptr);
    s->ptr = NULL;
}

KTEST(heap_stress, "heap", false)
{
    enum { SLOTS = 128, STEPS = 100000 };
    static struct sample slots[SLOTS];
    uint32_t state = 0xc41706;
    size_t before = pmm_stats(&physical_memory).free;
    size_t allocations = 0, releases = 0, mapped = 0;
    kprintf("HEAP seed=0x%x steps=%u range=1..65536 baseline=%zu\r\n", state, STEPS, before);
    for (unsigned i = 0; i < STEPS; i++) {
        struct sample *s = &slots[draw(&state) % SLOTS];
        if (s->ptr) {
            discard(s);
            releases++;
            continue;
        }
        // Spread requests over all size classes and force both endpoints.
        unsigned bits = 1 + draw(&state) % 16;
        s->size = 1 + (draw(&state) & ((1u << bits) - 1));
        if (allocations < 2)
            s->size = allocations ? 65536 : 1;
        s->mapped = s->size > 2048 && (draw(&state) & 1);
        enum alloc_flags flags = draw(&state) & 1 ? KM_ATOMIC : KM_SLEEP;
        s->ptr = s->mapped ? vmalloc(s->size, flags) : kmalloc(s->size, flags);
        KASSERT(s->ptr && !((uintptr_t)s->ptr % 16));
        s->pattern = ((uint64_t)i << 32) | draw(&state);
        pattern(s, false);
        allocations++;
        mapped += s->mapped;
    }
    KASSERT(allocations + releases == STEPS && mapped);
    for (size_t i = 0; i < SLOTS; i++) {
        if (slots[i].ptr) {
            discard(&slots[i]);
            releases++;
        }
    }
    KASSERT(allocations == releases);
    for (size_t size = 16; size <= 2048; size *= 2) {
        const struct object_cache *c = heap_class(size);
        KASSERT(c->size == size && !c->stats.live && !c->stats.pages && !c->stats.failures);
        KASSERT(c->stats.peak && c->stats.allocations == c->stats.frees);
    }
    KASSERT(pmm_stats(&physical_memory).free == before);
    kprintf("HEAP allocated=%zu verified=%zu virtual=%zu restored=%zu\r\n", allocations, releases,
            mapped, before);
}

static void fragmented_buffer(void)
{
    // Pin alternate frames so the next three pages cannot form a physical run.
    phys_addr held[10];
    for (size_t i = 0; i < 10; ++i)
        KASSERT(!alloc_frame(&physical_memory, false, &held[i]));
    for (size_t i = 0; i < 10; i += 2)
        KASSERT(!free_frames(&physical_memory, held[i], 1));
    struct sample s = {.size = 3 * PAGE_SIZE - 64, .pattern = 0xacab0021, .mapped = true};
    s.ptr = vmalloc(s.size, KM_SLEEP);
    KASSERT(s.ptr);
    virt_addr start = {(uintptr_t)s.ptr};
    struct translation a, b;
    KASSERT(!vm_translate(start, &a));
    KASSERT(!vm_translate((virt_addr){start.value + PAGE_SIZE}, &b));
    KASSERT(a.physical.value + PAGE_SIZE != b.physical.value);
    KASSERT(a.flags == (VM_READ | VM_WRITE | VM_GLOBAL) && b.flags == a.flags);
    pattern(&s, false);
    discard(&s);
    KASSERT(vm_translate(start, &a) == -VM_ENOENT);
    for (size_t i = 1; i < 10; i += 2)
        KASSERT(!free_frames(&physical_memory, held[i], 1));
}

KTEST(heap_contract, "heap", false)
{
    size_t before = pmm_stats(&physical_memory).free;
    KASSERT(!kmalloc(0, KM_SLEEP) && !vmalloc(0, KM_ATOMIC));
    KASSERT(!kmalloc(SIZE_MAX, KM_ATOMIC) && !vmalloc(SIZE_MAX, KM_SLEEP));
    KASSERT(!kmalloc(1, (enum alloc_flags)3));
    kfree(NULL);
    vfree(NULL);
    KASSERT(heap_class(1)->size == 16 && heap_class(17)->size == 32);
    KASSERT(heap_class(2048)->size == 2048 && !heap_class(2049));

    // Representative sizes only. Later owners choose their actual object layouts.
    static const char *const names[] = {"thread", "inode", "file"};
    for (size_t i = 0; i < 3; i++) {
        struct object_cache c;
        KASSERT(!cache_init(&c, names[i], 80 + i * 16));
        void *a = cache_alloc(&c, KM_ATOMIC), *b = cache_alloc(&c, KM_SLEEP);
        KASSERT(a && b && a != b && c.stats.live == 2);
        cache_free(&c, a);
        KASSERT(cache_alloc(&c, KM_SLEEP) == a);
        cache_free(&c, a);
        cache_free(&c, b);
        KASSERT(c.stats.frees == 3 && c.stats.peak == 2 && !c.stats.pages);
    }
    unsigned char *p = kmalloc(65536, KM_SLEEP);
    KASSERT(p);
    struct translation a, b;
    KASSERT(!vm_translate((virt_addr){(uintptr_t)p}, &a));
    KASSERT(!vm_translate((virt_addr){(uintptr_t)(p + 65535)}, &b));
    KASSERT(b.physical.value - a.physical.value == 65535);
    kfree(p);
    fragmented_buffer();
    KASSERT(pmm_stats(&physical_memory).free == before);
    kprintf("HEAP named caches, contiguous run and fragmented vmalloc verified\r\n");
}

#ifdef CHITOS_DEBUG
KTEST(heap_double_free, "heap", true)
{
    void *p = kmalloc(32, KM_SLEEP);
    void *keeper = kmalloc(32, KM_SLEEP);
    KASSERT(p && keeper);
    kfree(p);
    kprintf("HEAP repeating free in live slab\r\n");
    kfree(p);
}

KTEST(heap_redzone, "heap", true)
{
    volatile unsigned char *p = kmalloc(17, KM_ATOMIC);
    KASSERT(p);
    p[17] ^= 1;
    kfree((void *)p);
}
#endif
