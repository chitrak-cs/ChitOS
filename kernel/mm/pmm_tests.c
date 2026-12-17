#include "boot.h"
#include "diag.h"
#include "heap.h"
#include "log.h"
#include "pmm.h"
#include "string.h"
#include "vm.h"

static void baseline(struct frame_stats before)
{
    struct frame_stats after = pmm_stats(&physical_memory);
    KASSERT(after.free == before.free && after.total == before.total);
    KASSERT(after.bitmap.value == before.bitmap.value && after.bitmap_pages == before.bitmap_pages);
}

static void heap_rollback(void)
{
    // Two free frames cover a descriptor slab and one mapped page. The
    // second data page must fail. Neither the frame nor the VA may leak.
    virt_addr first, again;
    KASSERT(!vm_reserve(2, PAGE_SIZE, &first) && !vm_release(first, 2));
    KASSERT(pmm_stats(&physical_memory).free == 2);
    KASSERT(!vmalloc(PAGE_SIZE + 1, KM_ATOMIC));
    KASSERT(pmm_stats(&physical_memory).free == 2);
    KASSERT(!vm_reserve(2, PAGE_SIZE, &again) && again.value == first.value);
    struct translation t;
    KASSERT(vm_translate(first, &t) == -VM_ENOENT && !vm_release(again, 2));
}

// Walk the unmodified handoff copy, independent of the allocator's spans and
// search hint. M5 consumes only first-fit singles during bootstrap. Skip
// that prefix of eligible pages, including page tables and active stacks.
// Replaying the walk needs no scratch allocation even at exhaustion.
static size_t walk_frames(struct frame_stats before, phys_addr *last)
{
    size_t count = 0, busy = before.total - before.free;
    uint64_t bitmap_end = before.bitmap.value + before.bitmap_pages * PAGE_SIZE;
    for (size_t i = 0; i < boot.map.count; i++) {
        const struct limine_memmap_entry *e = &boot.map.entries[i];
        if (e->type != LIMINE_MEMMAP_USABLE)
            continue;
        for (uint64_t p = e->base; p < e->base + e->length; p += PAGE_SIZE) {
            if (p < LOW_RESERVED || (p >= before.bitmap.value && p < bitmap_end))
                continue;
            if (busy) {
                --busy;
                continue;
            }
            if (!last) {
                KASSERT(!free_frames(&physical_memory, (phys_addr){p}, 1));
                if (count == 1)
                    heap_rollback();
            } else {
                KASSERT(!alloc_frame(&physical_memory, false, last));
                KASSERT(last->value == p);
            }
            count++;
        }
    }
    return count;
}

KTEST(pmm_exhaust, "memory", false)
{
    struct frame_stats before = pmm_stats(&physical_memory);
    KASSERT(before.free && before.free < before.total);
    KASSERT(free_frames(&physical_memory, before.bitmap, 1) == -PMM_EINVAL);
    KASSERT(free_frames(&physical_memory, (phys_addr){0}, 1) == -PMM_EINVAL);
    KASSERT(free_frames(&physical_memory, boot.kernel, 1) == -PMM_EINVAL);
    phys_addr last = {0};
    KASSERT(walk_frames(before, &last) == before.free);
    KASSERT(!pmm_stats(&physical_memory).free);
    phys_addr frame = {123};
    KASSERT(alloc_frame(&physical_memory, false, &frame) == -PMM_ENOMEM);
    KASSERT(frame.value == 123);
    // A fresh lower-half path needs three table frames. Force failure after
    // the first allocation and prove it was unlinked and returned to the PMM.
    KASSERT(!free_frames(&physical_memory, last, 1));
    virt_addr va = {0x400000};
    KASSERT(vm_map(va, before.bitmap, PAGE_SIZE, VM_READ) == -VM_ENOMEM);
    struct translation t;
    KASSERT(vm_translate(va, &t) == -VM_ENOENT);
    KASSERT(pmm_stats(&physical_memory).free == 1);
    KASSERT(!alloc_frame(&physical_memory, false, &frame) && frame.value == last.value);
    KASSERT(walk_frames(before, NULL) == before.free);
    baseline(before);
    KASSERT(!alloc_frame(&physical_memory, false, &frame));
    KASSERT(!free_frames(&physical_memory, frame, 1));
    baseline(before);
    kprintf("PMM exhausted=%zu error=-12 restored=%zu\r\n", before.free, before.free);
}

KTEST(pmm_runs, "memory", false)
{
    struct frame_stats before = pmm_stats(&physical_memory);
    enum { ALIGN = 2 * 1024 * 1024, COUNT = 7, BYTES = COUNT * PAGE_SIZE };
    phys_addr first, again, roundtrip;
    virt_addr va;
    KASSERT(alloc_frames(&physical_memory, 0, ALIGN, false, &first) == -PMM_EINVAL);
    KASSERT(alloc_frames(&physical_memory, COUNT, 3, false, &first) == -PMM_EINVAL);
    KASSERT(!alloc_frames(&physical_memory, COUNT, ALIGN, false, &first));
    KASSERT(first.value % ALIGN == 0);
    KASSERT(hhdm_virtual(&boot.map, first, &va));
    KASSERT(hhdm_physical(&boot.map, va, &roundtrip) && roundtrip.value == first.value);
    memset((void *)va.value, 0xa5, BYTES);
    KASSERT(free_frames(&physical_memory, first, COUNT - 1) == -PMM_EINVAL);
    KASSERT(free_frames(&physical_memory, (phys_addr){first.value + PAGE_SIZE}, COUNT - 1) ==
            -PMM_EINVAL);
    KASSERT(pmm_stats(&physical_memory).free == before.free - COUNT);
    KASSERT(!free_frames(&physical_memory, first, COUNT));
    KASSERT(!alloc_frames(&physical_memory, COUNT, ALIGN, true, &again));
    KASSERT(again.value == first.value);
    const volatile unsigned char *bytes = (const volatile unsigned char *)va.value;
    for (size_t i = 0; i < BYTES; i++)
        KASSERT(!bytes[i]);
    KASSERT(!free_frames(&physical_memory, again, COUNT));
    baseline(before);
    kprintf("PMM aligned=2097152 pages=7 zeroed=28672 reused=1\r\n");
}

#ifdef CHITOS_DEBUG
KTEST(pmm_double_free, "memory", true)
{
    phys_addr frame;
    KASSERT(!alloc_frame(&physical_memory, true, &frame));
    KASSERT(!free_frames(&physical_memory, frame, 1));
    kprintf("PMM freeing again=0x%lx\r\n", frame.value);
    free_frames(&physical_memory, frame, 1);
}
#endif
