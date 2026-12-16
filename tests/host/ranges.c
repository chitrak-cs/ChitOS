#include "vm.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    size_t capacity = (VM_END - VM_BASE) / PAGE_SIZE;
    virt_addr a, b, c;
    assert(vm_reserve(1, 0, &a) == -VM_EINVAL);
    assert(vm_reserve(1, 3, &a) == -VM_EINVAL);
    assert(vm_reserve(0, PAGE_SIZE, &a) == -VM_EINVAL);
    assert(vm_reserve(SIZE_MAX, PAGE_SIZE, &a) == -VM_EINVAL);
    assert(vm_reserve(1, 1UL << 63, &a) == -VM_ENOMEM);
    assert(vm_reserve(1, 1, NULL) == -VM_EINVAL);
    assert(!vm_reserve(1, 1, &a) && a.value == VM_BASE);
    assert(!vm_reserve(3, LARGE_PAGE, &b) && b.value == VM_BASE + LARGE_PAGE);
    assert(!vm_reserve(511, PAGE_SIZE, &c) && c.value == VM_BASE + PAGE_SIZE);
    assert(vm_reserved(c, 511) && !vm_reserved(c, 510));
    assert(vm_release(c, 512) == -VM_EINVAL);
    assert(!vm_release(b, 3) && !vm_release(a, 1) && !vm_release(c, 511));
    assert(vm_release(c, 511) == -VM_ENOENT);
    assert(!vm_reserve(capacity, PAGE_SIZE, &a) && a.value == VM_BASE);
    assert(vm_reserve(1, PAGE_SIZE, &b) == -VM_ENOMEM);
    assert(!vm_release(a, capacity));
    virt_addr slots[256];
    for (size_t i = 0; i < 256; ++i)
        assert(!vm_reserve(1, PAGE_SIZE, &slots[i]) && slots[i].value == VM_BASE + i * PAGE_SIZE);
    assert(vm_reserve(1, PAGE_SIZE, &b) == -VM_ENOMEM);
    for (size_t i = 0; i < 256; i += 2)
        assert(!vm_release(slots[i], 1));
    for (size_t i = 0; i < 256; i += 2)
        assert(!vm_reserve(1, PAGE_SIZE, &a) && a.value == slots[i].value);
    for (size_t i = 0; i < 256; ++i)
        assert(!vm_release(slots[i], 1));
    assert(!vm_reserve(capacity, 1, &a));
    puts("PASS  virtual reservation alignment, overflow, fragmentation, capacity and reuse");
}
