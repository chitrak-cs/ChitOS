#pragma once
#include "bootmem.h"

// All operations are BSP-only with IF clear. M12 must serialize changes and
// wait for remote TLB invalidations before reusing pages or paging structures.
#define VM_BASE 0xffffc00000000000UL
#define VM_END 0xffffc10000000000UL
#define IMAGE_BASE 0xffffffff80000000UL
#define MODULE_BASE 0xffffffffa0000000UL
enum { LARGE_PAGE = 2 * 1024 * 1024, STACK_BYTES = 65536, IST_BYTES = 16384 };
enum { VM_ENOENT = 2, VM_ENOMEM = 12, VM_EEXIST = 17, VM_EINVAL = 22 };
enum vm_flags {
    VM_READ = 1,
    VM_WRITE = 2,
    VM_EXEC = 4,
    VM_USER = 8,
    VM_GLOBAL = 16,
    VM_WB = 0,
    VM_WC = 32,
    VM_UC = 64
};

struct translation {
    phys_addr physical;
    size_t size;
    unsigned flags;
};

// Map, remove or protect one complete leaf. The caller owns its backing frame.
int vm_map(virt_addr va, phys_addr pa, size_t size, unsigned flags);
int vm_unmap(virt_addr va, size_t size);
int vm_protect(virt_addr va, size_t size, unsigned flags);
int vm_translate(virt_addr va, struct translation *result);
void tlb_invalidate(virt_addr va);
void tlb_flush(void);

int vm_reserve(size_t npages, size_t alignment, virt_addr *out);
bool vm_reserved(virt_addr base, size_t npages);
int vm_release(virt_addr base, size_t npages);
int map_mmio(phys_addr base, size_t bytes, virt_addr *out);
int unmap_mmio(virt_addr address, size_t bytes);

struct kernel_stack {
    virt_addr guard;
    uintptr_t top;
};
extern struct kernel_stack kernel_stacks[4];
_Noreturn void vm_init(void (*continuation)(void));
