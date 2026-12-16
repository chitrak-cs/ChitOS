#include "pmm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { N = 257 };
static _Alignas(PAGE_SIZE) unsigned char ram[N][PAGE_SIZE];
static struct frame_pool pool;
static struct boot_map map;

static bool copy(struct limine_memmap_entry *ranges, size_t n)
{
    struct limine_memmap_entry *entries[MAP_LIMIT];
    for (size_t i = 0; i < n; ++i)
        entries[i] = &ranges[i];
    struct limine_memmap_response response = {.entry_count = n, .entries = entries};
    virt_addr offset = {(uintptr_t)ram - LOW_RESERVED};
    return boot_map_copy(&map, &response, offset);
}

static void check_map(void)
{
    struct limine_memmap_entry a[] = {{0, LOW_RESERVED, LIMINE_MEMMAP_USABLE},
                                      {LOW_RESERVED, PAGE_SIZE, LIMINE_MEMMAP_USABLE},
                                      {LOW_RESERVED + PAGE_SIZE, 6000, LIMINE_MEMMAP_RESERVED},
                                      {LOW_RESERVED + PAGE_SIZE + 1, 33, 99}};
    assert(copy(a, 4));
    a[0].length = 0;
    assert(map.entries[0].length == LOW_RESERVED);
    assert(pmm_init(&pool, &map) == -PMM_ENOMEM);
    assert(!copy(a, 4));
    a[0].length = LOW_RESERVED + PAGE_SIZE;
    assert(!copy(a, 4));
    a[0].length = LOW_RESERVED - 1;
    assert(!copy(a, 4));
    a[0].length = LOW_RESERVED;
    a[3].length = UINT64_MAX;
    assert(!copy(a, 4));
    a[3] = (struct limine_memmap_entry){LOW_RESERVED + 2 * PAGE_SIZE, PAGE_SIZE, 0};
    assert(!copy(a, 4)); // overlapped by reserved range
    a[3].base = 0;
    assert(!copy(a, 4));
    struct limine_memmap_entry *missing = NULL;
    struct limine_memmap_response response = {.entry_count = 1, .entries = &missing};
    assert(!boot_map_copy(&map, &response, (virt_addr){PAGE_SIZE}));
    missing = a;
    response.entry_count = MAP_LIMIT + 1;
    assert(!boot_map_copy(&map, &response, (virt_addr){PAGE_SIZE}));
    response.entry_count = 1;
    assert(!boot_map_copy(&map, &response, (virt_addr){UINTPTR_MAX - PAGE_SIZE + 1}));

    for (unsigned type = 0; type <= 9; ++type) {
        struct limine_memmap_entry e = {LOW_RESERVED, PAGE_SIZE, type};
        assert(copy(&e, 1));
        bool mapped = type != 1 && type != 4 && type != 9;
        virt_addr va;
        phys_addr pa;
        assert(!hhdm_physical(&map, (virt_addr){map.hhdm.value - 1}, &pa));
        assert(!hhdm_virtual(&map, (phys_addr){LOW_RESERVED + PAGE_SIZE}, &va));
        assert(hhdm_virtual(&map, (phys_addr){LOW_RESERVED + 7}, &va) == mapped);
        if (mapped) {
            assert(va.value == (uintptr_t)ram + 7);
            assert(hhdm_physical(&map, va, &pa) && pa.value == LOW_RESERVED + 7);
        }
        assert(pmm_init(&pool, &map) == -PMM_ENOMEM);
    }
}

static void check_sparse(void)
{
    // Over 16384 frames require two bitmap pages. Skip the first tiny span.
    // Only the bitmap and the first frame are dereferenced in this fixture.
    struct limine_memmap_entry ranges[] = {{LOW_RESERVED, PAGE_SIZE, 0},
                                           {LOW_RESERVED + 2 * PAGE_SIZE, 16383 * PAGE_SIZE, 0},
                                           {1UL << 40, PAGE_SIZE, 0}};
    assert(copy(ranges, 3));
    assert(!pmm_init(&pool, &map));
    struct frame_stats stats = pmm_stats(&pool);
    assert(stats.total == 16383 && stats.bitmap_pages == 2 && stats.bitmap.value == ranges[1].base);
    phys_addr a, b, c;
    assert(!alloc_frame(&pool, true, &a) && a.value == LOW_RESERVED);
    assert(!alloc_frames(&pool, 16381, PAGE_SIZE, false, &b));
    assert(!alloc_frames(&pool, 1, 1UL << 40, false, &c) && c.value == ranges[2].base);
    assert(!pmm_stats(&pool).free);
    assert(!free_frames(&pool, b, 16381));
    assert(!free_frames(&pool, a, 1));
    assert(!free_frames(&pool, c, 1));
    assert(pmm_stats(&pool).free == stats.total);
}

static unsigned seed = 0xc41704;
static unsigned draw(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}

// Independent byte-per-page first-fit oracle. Index zero contains the bitmap.
static size_t available(const bool used[N], size_t count, size_t align)
{
    for (size_t page = 1; page + count <= N; page++) {
        if ((LOW_RESERVED + page * PAGE_SIZE) % align)
            continue;
        size_t n = 0;
        while (n < count && !used[page + n])
            ++n;
        if (n == count)
            return page;
    }
    return N;
}

static void stress(void)
{
    struct limine_memmap_entry ranges[] = {
        {0, LOW_RESERVED + PAGE_SIZE * 2, 0},
        {LOW_RESERVED + PAGE_SIZE * 2, PAGE_SIZE * 94, 0},
        {LOW_RESERVED + PAGE_SIZE * 96, 1, 99},
        {LOW_RESERVED + PAGE_SIZE * 97, PAGE_SIZE * (N - 97), 0}};
    assert(copy(ranges, 4));
    memset(ram, 0xa5, sizeof(ram));
    assert(!pmm_init(&pool, &map));
    bool used[N] = {[0] = true, [96] = true};
    size_t counts[N] = {0};
    size_t left = N - 2;
    assert(pmm_stats(&pool).free == left);
    phys_addr a = {0};
    assert(alloc_frames(&pool, 161, 1, false, &a) == -PMM_ENOMEM);
    assert(alloc_frames(&pool, 1, 1UL << 63, false, &a) == -PMM_ENOMEM);
    assert(alloc_frames(&pool, SIZE_MAX, 1, false, &a) == -PMM_ENOMEM);
    assert(alloc_frames(&pool, 0, 1, false, &a) == -PMM_EINVAL);
    assert(alloc_frames(&pool, 1, 0, false, &a) == -PMM_EINVAL);
    assert(alloc_frames(&pool, 1, 3, false, &a) == -PMM_EINVAL);
    assert(alloc_frame(&pool, false, NULL) == -PMM_EINVAL);
    assert(!alloc_frames(&pool, 95, 1, true, &a));
    assert(a.value == LOW_RESERVED + PAGE_SIZE);
    phys_addr b;
    assert(!alloc_frame(&pool, false, &b));
    assert(b.value == LOW_RESERVED + 97 * PAGE_SIZE);
    assert(free_frames(&pool, a, 96) == -PMM_EINVAL);
    assert(free_frames(&pool, a, SIZE_MAX) == -PMM_EINVAL);
    assert(!free_frames(&pool, b, 1) && !free_frames(&pool, a, 95));
    assert(free_frames(&pool, a, 95) == -PMM_EALREADY);
    assert(!alloc_frame(&pool, false, &a) && !alloc_frame(&pool, false, &b));
    assert(free_frames(&pool, a, 2) == -PMM_EINVAL);
    assert(!free_frames(&pool, a, 1) && !free_frames(&pool, b, 1));

    printf("PMM stress seed=%#x\n", seed);
    for (size_t step = 0; step < 20000; step++) {
        if (draw() % 2 && left < N - 2) {
            size_t i = draw() % N;
            while (!counts[i])
                i = (i + 1) % N;
            assert(!free_frames(&pool, (phys_addr){LOW_RESERVED + i * PAGE_SIZE}, counts[i]));
            for (size_t j = 0; j < counts[i]; j++)
                used[i + j] = false;
            left += counts[i];
            counts[i] = 0;
        } else {
            size_t n = 1 + draw() % 21;
            size_t align = 1UL << (10 + draw() % 10);
            size_t page = available(used, n, align);
            phys_addr out = {123};
            int rc = alloc_frames(&pool, n, align, false, &out);
            if (page == N) {
                assert(rc == -PMM_ENOMEM && out.value == 123);
            } else {
                assert(!rc && out.value == LOW_RESERVED + page * PAGE_SIZE);
                counts[page] = n;
                left -= n;
                for (size_t i = 0; i < n; ++i)
                    used[page + i] = true;
            }
        }
        assert(pmm_stats(&pool).free == left);
    }
    for (size_t i = 0; i < N; ++i)
        if (counts[i])
            assert(!free_frames(&pool, (phys_addr){LOW_RESERVED + i * PAGE_SIZE}, counts[i]));
    assert(pmm_stats(&pool).free == N - 2);
    for (size_t i = 0; i < PAGE_SIZE; i++)
        assert(ram[96][i] == 0xa5);
}

int main(void)
{
    check_map();
    check_sparse();
    stress();
    puts("PASS  boot map, HHDM, sparse bitmap, invalid frees and 20000 model comparisons");
}
