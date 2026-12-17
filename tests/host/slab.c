#include "../../kernel/mm/slab.h"
#include "bootmem.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static _Alignas(PAGE_SIZE) unsigned char pages[3][PAGE_SIZE];
static bool owned[3];
static enum alloc_flags observed;

void *slab_page_get(enum alloc_flags flags)
{
    observed = flags;
    for (size_t i = 0; i < 3; ++i) {
        if (!owned[i]) {
            owned[i] = true;
            memset(pages[i], 0x5a, PAGE_SIZE);
            return pages[i];
        }
    }
    return NULL;
}

void slab_page_put(void *page)
{
    for (size_t i = 0; i < 3; i++)
        if (page == pages[i]) {
            assert(owned[i]);
            owned[i] = false;
            return;
        }
    assert(0);
}

int main(void)
{
    struct object_cache c, other;
    assert(cache_init(&c, "", 1) && cache_init(&c, "bad", 0) && cache_init(&c, "bad", 2049));
    assert(!cache_init(&other, "other", 96));
    for (size_t size = 16; size <= 2048; size *= 2) {
        assert(!cache_init(&c, "test", size));
        void *objects[3 * PAGE_SIZE / 16];
        size_t count = 3 * c.capacity;
        for (size_t i = 0; i < count; i++) {
            objects[i] = cache_alloc(&c, KM_ATOMIC);
            assert(objects[i] && !((uintptr_t)objects[i] % 16));
            memset(objects[i], (int)i, size);
        }
        assert(observed == KM_ATOMIC && !cache_alloc(&c, KM_SLEEP));
        assert(observed == KM_SLEEP && c.stats.failures == 1 && c.stats.live == count);
        assert(c.stats.pages == 3 && c.stats.peak == count);
        for (size_t parity = 0; parity < 2; parity++)
            for (size_t i = parity; i < count; i += 2) {
                for (size_t j = 0; j < size; j++)
                    assert(((unsigned char *)objects[i])[j] == (unsigned char)i);
                assert(!slab_free(&c, objects[i]));
            }
        assert(!c.stats.live && !c.stats.pages && !c.pages && c.stats.frees == count);
        assert(c.stats.allocations == count && !owned[0] && !owned[1] && !owned[2]);
    }
    assert(!cache_init(&c, "file", 93));
    unsigned char *a = slab_alloc(&c, 77, KM_SLEEP);
    void *b = cache_alloc(&c, KM_ATOMIC);
    assert(a && b && !slab_alloc(&c, 94, KM_SLEEP));
    assert(slab_free(&other, a) == -SLAB_FOREIGN);
    assert(slab_free(&c, a + 1) == -SLAB_INVALID);
#ifdef CHITOS_DEBUG
    a[-1] ^= 1;
    assert(slab_free(&c, a) == -SLAB_CORRUPT);
    a[-1] ^= 1;
    a[77] ^= 1;
    assert(slab_free(&c, a) == -SLAB_CORRUPT);
    a[77] ^= 1;
#endif
    assert(c.stats.live == 2 && !slab_free(&c, a));
#ifdef CHITOS_DEBUG
    for (size_t i = 0; i < c.size; i++)
        assert(a[i] == 0xdd);
#endif
    assert(slab_free(&c, a) == -SLAB_DOUBLE && cache_alloc(&c, KM_SLEEP) == a);
    assert(!slab_free(&c, a) && !slab_free(&c, b));
    assert(slab_free(&c, b) == -SLAB_FOREIGN && !c.stats.live);
    puts("PASS  mock slabs, exhaustion, exact frees, alignment, counters and reuse");
}
