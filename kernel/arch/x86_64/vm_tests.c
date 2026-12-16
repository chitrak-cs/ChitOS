#include "boot.h"
#include "diag.h"
#include "log.h"
#include "paging.h"
#include "pmm.h"

extern const char __kernel_start[], __rodata_start[], __data_start[], __kernel_end[];

static void check_mapping(uintptr_t address, uint64_t physical, unsigned flags, size_t size)
{
    struct translation t;
    KASSERT(!vm_translate((virt_addr){address}, &t));
    KASSERT(t.physical.value == physical && t.flags == flags && t.size == size);
}

static void check_image(uintptr_t start, uintptr_t end, unsigned flags)
{
    for (uintptr_t va = start; va < end; va += PAGE_SIZE) {
        uint64_t pa = boot.kernel.value + (va - IMAGE_BASE);
        check_mapping(va, pa, flags, PAGE_SIZE);
        check_mapping(boot.map.hhdm.value + pa, pa, VM_READ | VM_GLOBAL, PAGE_SIZE);
    }
}

KTEST(vm_layout, "vm", false)
{
    KASSERT(paging_controls_ok());
    unsigned ro = VM_READ | VM_GLOBAL, rw = ro | VM_WRITE;
    check_image((uintptr_t)__kernel_start, (uintptr_t)__rodata_start, ro | VM_EXEC);
    check_image((uintptr_t)__rodata_start, (uintptr_t)__data_start, ro);
    check_image((uintptr_t)__data_start, (uintptr_t)__kernel_end, rw);
    uintptr_t pc = (uintptr_t)vm_layout;
    check_mapping(pc, boot.kernel.value + (pc - IMAGE_BASE), ro | VM_EXEC, PAGE_SIZE);
    check_mapping(boot.map.hhdm.value + boot.framebuffer.value, boot.framebuffer.value, rw | VM_WC,
                  PAGE_SIZE);
    struct translation t;
    KASSERT(vm_translate((virt_addr){PAGE_SIZE}, &t) == -VM_ENOENT);
    KASSERT(vm_translate((virt_addr){MODULE_BASE}, &t) == -VM_ENOENT);
    for (unsigned i = 0; i < 4; ++i) {
        struct kernel_stack s = kernel_stacks[i];
        KASSERT(vm_translate(s.guard, &t) == -VM_ENOENT);
        KASSERT(s.top - s.guard.value == PAGE_SIZE + (i ? IST_BYTES : STACK_BYTES));
        for (uintptr_t va = s.guard.value + PAGE_SIZE; va < s.top; va += PAGE_SIZE) {
            KASSERT(!vm_translate((virt_addr){va}, &t));
            KASSERT(t.flags == rw && t.size == PAGE_SIZE);
        }
    }
    size_t large = 0;
    for (size_t i = 0; i < boot.map.count; ++i) {
        const struct limine_memmap_entry *e = &boot.map.entries[i];
        if (e->type != LIMINE_MEMMAP_USABLE)
            continue;
        for (uint64_t pa = e->base; pa < e->base + e->length;) {
            uintptr_t va = boot.map.hhdm.value + pa;
            KASSERT(!vm_translate((virt_addr){va}, &t));
            KASSERT(t.physical.value == pa && t.flags == rw && !(pa % t.size));
            KASSERT(t.size <= e->base + e->length - pa);
            check_mapping(va + t.size - 1, pa + t.size - 1, rw, t.size);
            large += t.size == LARGE_PAGE;
            pa += t.size;
        }
    }
    KASSERT(large);
    kprintf("VM image=RX/R/RW aliases=R stacks=4 guards=4 framebuffer=WC large=%zu\r\n", large);
}

static void test_remap(void)
{
    virt_addr va, direct;
    phys_addr a, b;
    KASSERT(!vm_reserve(1, LARGE_PAGE, &va));
    KASSERT(!alloc_frame(&physical_memory, true, &a));
    KASSERT(!alloc_frame(&physical_memory, true, &b));
    unsigned rw = VM_READ | VM_WRITE | VM_GLOBAL;
    KASSERT(vm_map((virt_addr){0}, a, PAGE_SIZE, rw) == -VM_EINVAL);
    KASSERT(vm_map((virt_addr){1UL << 47}, a, PAGE_SIZE, rw) == -VM_EINVAL);
    KASSERT(vm_map(va, a, PAGE_SIZE, rw | VM_EXEC) == -VM_EINVAL);
    KASSERT(vm_map(va, a, PAGE_SIZE, VM_READ | VM_USER) == -VM_EINVAL);
    KASSERT(!vm_map(va, a, PAGE_SIZE, rw));
    KASSERT(vm_map(va, b, PAGE_SIZE, rw) == -VM_EEXIST);
    KASSERT(vm_unmap(va, LARGE_PAGE) == -VM_EINVAL);
    KASSERT(vm_protect(va, PAGE_SIZE, rw | VM_UC) == -VM_EINVAL);
    volatile uint64_t *p = (volatile uint64_t *)va.value;
    *p = 0x1234;
    KASSERT(hhdm_virtual(&boot.map, a, &direct));
    KASSERT(*(volatile uint64_t *)direct.value == 0x1234);
    KASSERT(!vm_protect(va, PAGE_SIZE, VM_READ));
    check_mapping(va.value + 7, a.value + 7, VM_READ, PAGE_SIZE);
    KASSERT(*p == 0x1234);
    KASSERT(!vm_unmap(va, PAGE_SIZE));
    KASSERT(vm_unmap(va, PAGE_SIZE) == -VM_ENOENT);
    KASSERT(!vm_map(va, b, PAGE_SIZE, rw));
    KASSERT(*p == 0);
    *p = 0x5678;
    tlb_flush();
    KASSERT(*p == 0x5678 && *(volatile uint64_t *)direct.value == 0x1234);
    KASSERT(!vm_unmap(va, PAGE_SIZE));
    KASSERT(!vm_release(va, 1));
    // Lower-half test mapping only, removed before leaving the test.
    virt_addr user = {0x400000};
    KASSERT(!vm_map(user, a, PAGE_SIZE, VM_READ | VM_USER));
    check_mapping(user.value, a.value, VM_READ | VM_USER, PAGE_SIZE);
    KASSERT(!vm_unmap(user, PAGE_SIZE));
    KASSERT(!free_frames(&physical_memory, a, 1));
    KASSERT(!free_frames(&physical_memory, b, 1));
}

static void test_large(void)
{
    virt_addr va;
    phys_addr pa;
    size_t count = LARGE_PAGE / PAGE_SIZE;
    KASSERT(!vm_reserve(count, LARGE_PAGE, &va));
    KASSERT(!alloc_frames(&physical_memory, count, LARGE_PAGE, false, &pa));
    KASSERT(!vm_map(va, pa, LARGE_PAGE, VM_READ));
    KASSERT(vm_map(va, pa, PAGE_SIZE, VM_READ) == -VM_EEXIST);
    KASSERT(vm_unmap(va, PAGE_SIZE) == -VM_EINVAL);
    KASSERT(!vm_protect(va, LARGE_PAGE, VM_READ | VM_WRITE));
    check_mapping(va.value + 4097, pa.value + 4097, VM_READ | VM_WRITE, LARGE_PAGE);
    KASSERT(!vm_unmap(va, LARGE_PAGE));
    KASSERT(!free_frames(&physical_memory, pa, count));
    KASSERT(!vm_release(va, count));
}

KTEST(vm_mapping, "vm", false)
{
    size_t before = pmm_stats(&physical_memory).free;
    test_remap();
    test_large();
    // Map two pages of the q35 device hole. Do not access device registers.
    virt_addr io;
    KASSERT(map_mmio(boot.kernel, 1, &io) == -VM_EINVAL);
    KASSERT(map_mmio(boot.framebuffer, 1, &io) == -VM_EINVAL);
    KASSERT(map_mmio((phys_addr){UINT64_MAX}, 2, &io) == -VM_EINVAL);
    phys_addr base = {0xfec00ffc};
    KASSERT(!map_mmio(base, 8, &io));
    for (size_t i = 0; i < 8; i++)
        check_mapping(io.value + i, base.value + i, VM_READ | VM_WRITE | VM_GLOBAL | VM_UC,
                      PAGE_SIZE);
    KASSERT(unmap_mmio(io, 1) == -VM_EINVAL);
    KASSERT(!unmap_mmio(io, 8));
    KASSERT(unmap_mmio(io, 8) == -VM_EINVAL);
    KASSERT(pmm_stats(&physical_memory).free == before);
    kprintf("VM map protect remap user 2M MMIO=UC TLB frames restored\r\n");
}
