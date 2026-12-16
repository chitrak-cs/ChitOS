#include "paging.h"
#include "boot.h"
#include "cpu.h"
#include "diag.h"
#include "pmm.h"

// Intel SDM vol. 3A §§5.5, 5.10.4 and 14.12. PAT[0]=WB, PAT[3]=UC,
// PAT[5]=WC, matching the Limine revision 6 handoff on both sides of CR3.
enum {
    PRESENT = 1,
    WRITABLE = 2,
    USER = 4,
    PWT = 8,
    PCD = 16,
    PS = 128,
    GLOBAL = 256,
    LARGE_PAT = 4096,
    PGE = 1 << 7,
    WP = 1 << 16,
    NXE = 1 << 11,
    PAT_MSR = 0x277,
    EFER = 0xc0000080
};
#define NX (1UL << 63)
#define ADDRESS 0x000ffffffffff000UL
#define PAT_LAYOUT 0x0007010500070406UL
static phys_addr root;
static bool live;

static uintptr_t read_cr4(void)
{
    uintptr_t cr4;
    __asm__ volatile("mov %%cr4,%0" : "=r"(cr4));
    return cr4;
}

static uintptr_t read_cr0(void)
{
    uintptr_t cr0;
    __asm__ volatile("mov %%cr0,%0" : "=r"(cr0));
    return cr0;
}

static uint64_t read_msr(unsigned reg)
{
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(reg));
    return ((uint64_t)hi << 32) | lo;
}

static void write_msr(unsigned reg, uint64_t value)
{
    __asm__ volatile("wrmsr" : : "c"(reg), "a"((uint32_t)value), "d"(value >> 32) : "memory");
}

phys_addr active_root(void)
{
    uintptr_t cr3;
    __asm__ volatile("mov %%cr3,%0" : "=r"(cr3) : : "memory");
    return (phys_addr){cr3 & ADDRESS};
}

phys_addr paging_root(void)
{
    return root;
}

void tlb_invalidate(virt_addr va)
{
    __asm__ volatile("invlpg (%0)" : : "r"(va.value) : "memory");
}

void tlb_flush(void)
{
    // Toggling PGE also drops global entries. PCID stays disabled.
    uintptr_t cr4 = read_cr4();
    __asm__ volatile("mov %0,%%cr4; mov %1,%%cr4" : : "r"(cr4 ^ PGE), "r"(cr4) : "memory");
}

void paging_enable(void)
{
    KASSERT(boot_cpu.nx && boot_cpu.pat && boot_cpu.pge);
    // The live loader mappings only use slots 0 and 5. Do not change the
    // memory type of any live alias. Set the remaining slots deterministically.
    KASSERT((read_msr(PAT_MSR) & 0xffffffffffffUL) == (PAT_LAYOUT & 0xffffffffffffUL));
    write_msr(PAT_MSR, PAT_LAYOUT);
    tlb_flush();
    write_msr(EFER, read_msr(EFER) | NXE);
    __asm__ volatile("mov %0,%%cr0; mov %1,%%cr4"
                     :
                     : "r"(read_cr0() | WP), "r"(read_cr4() | PGE)
                     : "memory");
    live = true;
}

bool paging_controls_ok(void)
{
    return active_root().value == root.value && (read_cr0() & WP) && (read_cr4() & PGE) &&
           (read_msr(EFER) & NXE) && read_msr(PAT_MSR) == PAT_LAYOUT;
}

void paging_create(void)
{
    KASSERT(!root.value && boot_cpu.physical_bits >= 32 && boot_cpu.physical_bits <= 52);
    KASSERT(!alloc_frame(&physical_memory, true, &root));
}

static uint64_t *table(phys_addr frame)
{
    virt_addr address;
    KASSERT(hhdm_virtual(&boot.map, frame, &address));
    return (uint64_t *)address.value;
}

static bool valid_va(uintptr_t va)
{
    return (va >= PAGE_SIZE && va < (1UL << 47)) || va >= 0xffff800000000000UL;
}

static bool valid_flags(virt_addr va, unsigned flags)
{
    unsigned known = VM_READ | VM_WRITE | VM_EXEC | VM_USER | VM_GLOBAL | VM_WC | VM_UC;
    return (flags & VM_READ) && !(flags & ~known) && !((flags & VM_WRITE) && (flags & VM_EXEC)) &&
           !((flags & VM_USER) && ((flags & VM_GLOBAL) || va.value >= (1UL << 47))) &&
           !((flags & VM_UC) && (flags & VM_WC));
}

static uint64_t attributes(unsigned flags, size_t size)
{
    uint64_t bits = PRESENT | (size == LARGE_PAGE ? PS : 0);
    if (flags & VM_WRITE)
        bits |= WRITABLE;
    if (!(flags & VM_EXEC))
        bits |= NX;
    if (flags & VM_USER)
        bits |= USER;
    if (flags & VM_GLOBAL)
        bits |= GLOBAL;
    if (flags & VM_UC)
        bits |= PWT | PCD;
    if (flags & VM_WC)
        bits |= PWT | (size == LARGE_PAGE ? LARGE_PAT : PS);
    return bits;
}

static unsigned decode(uint64_t entry, size_t size)
{
    unsigned flags = VM_READ;
    if (entry & WRITABLE)
        flags |= VM_WRITE;
    if (!(entry & NX))
        flags |= VM_EXEC;
    if (entry & USER)
        flags |= VM_USER;
    if (entry & GLOBAL)
        flags |= VM_GLOBAL;
    if (entry & PCD)
        flags |= VM_UC;
    if (entry & (size == LARGE_PAGE ? LARGE_PAT : PS))
        flags |= VM_WC;
    return flags;
}

struct path {
    uint64_t *slot[4];
    unsigned depth;
};

static bool empty(uint64_t *entries)
{
    for (unsigned i = 0; i < 512; ++i)
        if (entries[i] & PRESENT)
            return false;
    return true;
}

// Unlink empty tables before returning their frames. Invalidate before reuse.
static void prune(struct path *path, virt_addr va)
{
    while (path->depth) {
        uint64_t *parent = path->slot[--path->depth];
        phys_addr child = {*parent & ADDRESS};
        if (!empty(table(child)))
            break;
        *parent = 0;
        if (live)
            tlb_invalidate(va);
        KASSERT(!free_frames(&physical_memory, child, 1));
    }
}

// With create_size=0, stop at the first leaf of either size or a missing entry.
// Ancestors allow writes and (only in the lower half) user access. Leaves
// enforce the final permissions. The root itself is never released.
static int walk(virt_addr va, size_t create_size, struct path *path)
{
    if (!valid_va(va.value))
        return -VM_EINVAL;
    phys_addr frame = root;
    for (unsigned depth = 0; depth < 4; ++depth) {
        unsigned shift = 39 - 9 * depth;
        uint64_t *slot = &table(frame)[(va.value >> shift) & 511];
        path->slot[depth] = slot;
        path->depth = depth;
        if (depth == 3 || (depth == 2 && (create_size == LARGE_PAGE || (*slot & PS))))
            return 0;
        if (!(*slot & PRESENT)) {
            if (!create_size)
                return -VM_ENOENT;
            if (alloc_frame(&physical_memory, true, &frame)) {
                prune(path, va);
                return -VM_ENOMEM;
            }
            *slot = frame.value | PRESENT | WRITABLE | (va.value < (1UL << 47) ? USER : 0);
        } else {
            frame.value = *slot & ADDRESS;
        }
    }
    return -VM_EINVAL;
}

int vm_map(virt_addr va, phys_addr pa, size_t size, unsigned flags)
{
    if ((size != PAGE_SIZE && size != LARGE_PAGE) || (va.value | pa.value) % size ||
        pa.value >= (1UL << boot_cpu.physical_bits) || !valid_flags(va, flags))
        return -VM_EINVAL;
    struct path path;
    int rc = walk(va, size, &path);
    if (rc)
        return rc;
    uint64_t *slot = path.slot[path.depth];
    if (*slot & PRESENT)
        return -VM_EEXIST;
    *slot = pa.value | attributes(flags, size);
    if (live)
        tlb_invalidate(va);
    return 0;
}

static int lookup(virt_addr va, struct path *path, struct translation *result)
{
    int rc = walk(va, 0, path);
    if (rc)
        return rc;
    uint64_t entry = *path->slot[path->depth];
    if (!(entry & PRESENT))
        return -VM_ENOENT;
    size_t size = path->depth == 2 ? LARGE_PAGE : PAGE_SIZE;
    result->physical.value = (entry & ADDRESS & ~(size - 1)) | (va.value & (size - 1));
    result->size = size;
    result->flags = decode(entry, size);
    return 0;
}

int vm_translate(virt_addr va, struct translation *result)
{
    struct path path;
    return result ? lookup(va, &path, result) : -VM_EINVAL;
}

static int change(virt_addr va, size_t size, unsigned flags)
{
    if ((size != PAGE_SIZE && size != LARGE_PAGE) || va.value % size)
        return -VM_EINVAL;
    struct translation t;
    struct path path;
    int rc = lookup(va, &path, &t);
    if (rc)
        return rc;
    if (t.size != size)
        return -VM_EINVAL;
    uint64_t *slot = path.slot[path.depth];
    if (flags) {
        // A cache-type transition needs a separate alias and cache audit.
        if ((flags ^ t.flags) & (VM_UC | VM_WC))
            return -VM_EINVAL;
        *slot = t.physical.value | attributes(flags, size);
    } else {
        *slot = 0;
    }
    tlb_invalidate(va);
    if (!flags)
        prune(&path, va);
    return 0;
}

int vm_unmap(virt_addr va, size_t size)
{
    return change(va, size, 0);
}

int vm_protect(virt_addr va, size_t size, unsigned flags)
{
    return valid_flags(va, flags) ? change(va, size, flags) : -VM_EINVAL;
}
