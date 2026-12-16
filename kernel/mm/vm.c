#include "vm.h"
#include "boot.h"
#include "cpu.h"
#include "diag.h"
#include "log.h"
#include "paging.h"
#include "pmm.h"

extern const char __kernel_start[], __rodata_start[], __data_start[], __kernel_end[];
extern _Noreturn void switch_vm(uintptr_t root, uintptr_t top, void (*continuation)(void));
struct kernel_stack kernel_stacks[4];
static size_t huge_pages;
static const unsigned rw = VM_READ | VM_WRITE | VM_GLOBAL;
static const unsigned ro = VM_READ | VM_GLOBAL;

static void image(uintptr_t start, uintptr_t end, unsigned flags)
{
    for (uintptr_t addr = start; addr < end; addr += PAGE_SIZE) {
        phys_addr frame = {boot.kernel.value + (addr - IMAGE_BASE)};
        KASSERT(!vm_map((virt_addr){addr}, frame, PAGE_SIZE, flags));
    }
}

static void direct_range(const struct limine_memmap_entry *e)
{
    unsigned flags;
    switch (e->type) {
    case LIMINE_MEMMAP_USABLE:
    case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
        flags = rw;
        break;
    case LIMINE_MEMMAP_FRAMEBUFFER:
        flags = rw | VM_WC;
        break;
    case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES:
    case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
    case LIMINE_MEMMAP_ACPI_NVS:
    case LIMINE_MEMMAP_RESERVED_MAPPED:
        flags = ro;
        break;
    default:
        return;
    }
    uint64_t end = e->base + e->length;
    KASSERT(end <= VM_BASE - boot.map.hhdm.value);
    for (uint64_t pa = e->base & ~(PAGE_SIZE - 1UL); pa < end;) {
        virt_addr va = {boot.map.hhdm.value + pa};
        // Never extend a large mapping across a hole or a cache-type boundary.
        bool large = e->type == LIMINE_MEMMAP_USABLE && !((pa | va.value) % LARGE_PAGE) &&
                     end - pa >= LARGE_PAGE;
        size_t size = large ? LARGE_PAGE : PAGE_SIZE;
        int rc = vm_map(va, (phys_addr){pa}, size, flags);
        if (rc == -VM_EEXIST) {
            // Firmware entries may share pages. Only identical aliases are safe.
            struct translation t;
            KASSERT(!vm_translate(va, &t) && t.physical.value == pa && t.flags == flags &&
                    t.size == size);
        } else {
            KASSERT(!rc);
            huge_pages += large;
        }
        pa += size;
    }
}

static void create_stack(struct kernel_stack *s, size_t bytes)
{
    KASSERT(!vm_reserve(1 + bytes / PAGE_SIZE, PAGE_SIZE, &s->guard));
    s->top = s->guard.value + PAGE_SIZE + bytes;
    for (uintptr_t va = s->guard.value + PAGE_SIZE; va < s->top; va += PAGE_SIZE) {
        phys_addr frame;
        KASSERT(!alloc_frame(&physical_memory, true, &frame));
        KASSERT(!vm_map((virt_addr){va}, frame, PAGE_SIZE, rw));
    }
}

_Noreturn void vm_init(void (*continuation)(void))
{
    KASSERT(boot.map.hhdm.value < VM_BASE && (uintptr_t)__kernel_start == IMAGE_BASE &&
            (uintptr_t)__kernel_end <= MODULE_BASE);
    if (!boot_cpu.nx || !boot_cpu.pat || !boot_cpu.pge)
        panic("paging requires NX, PAT and PGE");
    paging_create();
    image(IMAGE_BASE, (uintptr_t)__rodata_start, ro | VM_EXEC);
    image((uintptr_t)__rodata_start, (uintptr_t)__data_start, ro);
    image((uintptr_t)__data_start, (uintptr_t)__kernel_end, rw);
    for (size_t i = 0; i < boot.map.count; ++i)
        direct_range(&boot.map.entries[i]);

    create_stack(&kernel_stacks[0], STACK_BYTES);
    for (unsigned i = 1; i < 4; ++i)
        create_stack(&kernel_stacks[i], IST_BYTES);
    phys_addr old = active_root(), next = paging_root();
    KASSERT(old.value != next.value);
    log_message(INFO, "paging", "CR3 0x%lx -> 0x%lx / 2M leaves=%zu", old.value, next.value,
                huge_pages);
    paging_enable();
    switch_vm(next.value, kernel_stacks[0].top, continuation);
}

static size_t covering_pages(uintptr_t address, size_t bytes)
{
    if (!bytes || bytes - 1 > UINTPTR_MAX - address)
        return 0;
    return (address + (bytes - 1)) / PAGE_SIZE - address / PAGE_SIZE + 1;
}

static void remove_pages(virt_addr va, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        KASSERT(!vm_unmap((virt_addr){va.value + i * PAGE_SIZE}, PAGE_SIZE));
}

// Device drivers must supply a discovered physical aperture. Never probe a
// device here, or create a UC alias of an existing WB or WC direct mapping.
int map_mmio(phys_addr base, size_t bytes, virt_addr *out)
{
    size_t pages = covering_pages(base.value, bytes);
    if (!pages || !out || base.value + (bytes - 1) >= (1UL << boot_cpu.physical_bits))
        return -VM_EINVAL;
    size_t offset = base.value % PAGE_SIZE;
    base.value -= offset;
    for (size_t i = 0; i < boot.map.count; i++) {
        const struct limine_memmap_entry *e = &boot.map.entries[i];
        if (base.value < e->base + e->length && e->base < base.value + pages * PAGE_SIZE &&
            e->type != LIMINE_MEMMAP_RESERVED)
            return -VM_EINVAL;
    }

    virt_addr va;
    int rc = vm_reserve(pages, PAGE_SIZE, &va);
    if (rc)
        return rc;
    for (size_t i = 0; i < pages; ++i) {
        rc = vm_map((virt_addr){va.value + i * PAGE_SIZE}, (phys_addr){base.value + i * PAGE_SIZE},
                    PAGE_SIZE, rw | VM_UC);
        if (rc) {
            remove_pages(va, i);
            KASSERT(!vm_release(va, pages));
            return rc;
        }
    }
    out->value = va.value + offset;
    return 0;
}

int unmap_mmio(virt_addr address, size_t bytes)
{
    size_t pages = covering_pages(address.value, bytes);
    virt_addr base = {address.value & ~(PAGE_SIZE - 1UL)};
    if (!pages || !vm_reserved(base, pages))
        return -VM_EINVAL;
    for (size_t i = 0; i < pages; ++i) {
        struct translation t;
        if (vm_translate((virt_addr){base.value + i * PAGE_SIZE}, &t) || t.size != PAGE_SIZE ||
            t.flags != (rw | VM_UC))
            return -VM_EINVAL;
    }
    remove_pages(base, pages);
    return vm_release(base, pages);
}
