#include "vm.h"

// Sorted, non-overlapping half-open reservations. Storage must exist before
// the heap. Releasing an exact extent makes both neighboring gaps reusable.
static struct {
    uintptr_t start, end;
} ranges[256];
static size_t count;

int vm_reserve(size_t npages, size_t alignment, virt_addr *out)
{
    if (!out || !npages || npages > (VM_END - VM_BASE) / PAGE_SIZE || !alignment ||
        (alignment & (alignment - 1)))
        return -VM_EINVAL;
    if (count == sizeof(ranges) / sizeof(ranges[0]))
        return -VM_ENOMEM;
    size_t bytes = npages * PAGE_SIZE;
    uintptr_t start = VM_BASE;
    for (size_t i = 0; i <= count; ++i) {
        uintptr_t limit = i == count ? VM_END : ranges[i].start;
        size_t pad = (-start) & (alignment - 1);
        if (pad <= limit - start && bytes <= limit - start - pad) {
            start += pad;
            for (size_t j = count; j > i; j--)
                ranges[j] = ranges[j - 1];
            ranges[i].start = start;
            ranges[i].end = start + bytes;
            ++count;
            out->value = start;
            return 0;
        }
        if (i < count)
            start = ranges[i].end;
    }
    return -VM_ENOMEM;
}

int vm_release(virt_addr base, size_t npages)
{
    for (size_t i = 0; i < count; i++) {
        if (ranges[i].start != base.value)
            continue;
        if (npages != (ranges[i].end - base.value) / PAGE_SIZE)
            return -VM_EINVAL;
        --count;
        for (size_t j = i; j < count; ++j)
            ranges[j] = ranges[j + 1];
        return 0;
    }
    return -VM_ENOENT;
}

bool vm_reserved(virt_addr base, size_t npages)
{
    for (size_t i = 0; i < count; ++i)
        if (ranges[i].start == base.value)
            return npages == (ranges[i].end - base.value) / PAGE_SIZE;
    return false;
}
