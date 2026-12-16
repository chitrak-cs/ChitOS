#include "boot.h"
#include "diag.h"
#include "early.h"
#include "format.h"
#include "log.h"
#include "pmm.h"

struct boot_data boot;
struct frame_pool physical_memory;
extern const char __kernel_start[], __kernel_end[];

// Keep verbose maps on COM1 so the original boot checkpoints stay on screen.
static void report_map(void)
{
    static const char *const names[] = {[LIMINE_MEMMAP_USABLE] = "usable",
                                        [LIMINE_MEMMAP_RESERVED] = "reserved",
                                        [LIMINE_MEMMAP_ACPI_RECLAIMABLE] = "acpi-reclaimable",
                                        [LIMINE_MEMMAP_ACPI_NVS] = "acpi-nvs",
                                        [LIMINE_MEMMAP_BAD_MEMORY] = "bad",
                                        [LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE] = "loader",
                                        [LIMINE_MEMMAP_EXECUTABLE_AND_MODULES] = "image-modules",
                                        [LIMINE_MEMMAP_FRAMEBUFFER] = "framebuffer",
                                        [LIMINE_MEMMAP_RESERVED_MAPPED] = "reserved-mapped"};
    char line[128];
    for (size_t i = 0; i < boot.map.count; ++i) {
        const struct limine_memmap_entry *e = &boot.map.entries[i];
        ksnprintf(line, sizeof(line), "MEM range=%zu base=0x%lx length=0x%lx type=%lu\r\n", i,
                  e->base, e->length, e->type);
        serial_write(line);
    }
    // Include zero totals for known types. Preserve distinct unknown types.
    size_t known = sizeof(names) / sizeof(names[0]);
    for (size_t i = 0; i < known + boot.map.count; ++i) {
        uint64_t type = i < known ? i : boot.map.entries[i - known].type;
        if (i >= known && type < known)
            continue;
        uint64_t bytes = 0;
        bool duplicate = false;
        for (size_t j = 0; j < boot.map.count; ++j) {
            const struct limine_memmap_entry *e = &boot.map.entries[j];
            if (e->type != type)
                continue;
            if (i >= known && j < i - known) {
                duplicate = true;
                break;
            }
            if (__builtin_add_overflow(bytes, e->length, &bytes))
                panic("memory map total overflow");
        }
        if (!duplicate) {
            ksnprintf(line, sizeof(line), "MEM total=%lu kind=%s bytes=%lu\r\n", type,
                      type < known ? names[type] : "unknown", bytes);
            serial_write(line);
        }
    }
}

// Cross-check live objects against the usable whitelist before touching RAM.
static void check_reserved(phys_addr base, size_t size)
{
    if (size > UINT64_MAX - base.value)
        panic("invalid boot range");
    for (size_t i = 0; i < boot.map.count; i++) {
        const struct limine_memmap_entry *e = &boot.map.entries[i];
        if (e->type == LIMINE_MEMMAP_USABLE && e->base < base.value + size &&
            base.value < e->base + e->length)
            panic("live boot range marked usable");
    }
}

static phys_addr from_loader(const void *pointer)
{
    phys_addr pa;
    if (!hhdm_physical(&boot.map, (virt_addr){(uintptr_t)pointer}, &pa))
        panic("boot address outside HHDM");
    return pa;
}

static void copy_text(char *dest, size_t capacity, const char *src)
{
    if (!src)
        return;
    for (size_t i = 0; i < capacity; i++) {
        dest[i] = src[i];
        if (!src[i])
            return;
    }
    panic("boot module string too long");
}

static void copy_modules(const struct limine_module_response *modules)
{
    if (!modules)
        return;
    if (modules->module_count > sizeof(boot.modules) / sizeof(boot.modules[0]) ||
        (modules->module_count && !modules->modules))
        panic("invalid module list");
    boot.module_count = modules->module_count;
    for (size_t i = 0; i < boot.module_count; i++) {
        const struct limine_file *m = modules->modules[i];
        if (!m)
            panic("missing boot module");
        boot.modules[i].base = from_loader(m->address);
        boot.modules[i].size = m->size;
        check_reserved(boot.modules[i].base, m->size);
        copy_text(boot.modules[i].path, sizeof(boot.modules[i].path), m->path);
        copy_text(boot.modules[i].args, sizeof(boot.modules[i].args), m->string);
    }
}

void memory_init(const struct limine_memmap_response *source, virt_addr offset,
                 const struct limine_executable_address_response *image,
                 const struct limine_framebuffer *display, const struct limine_rsdp_response *rsdp,
                 const struct limine_mp_response *mp, const struct limine_module_response *modules)
{
    if (offset.value < 0xffff800000000000UL || !boot_map_copy(&boot.map, source, offset))
        panic("invalid Limine memory map or HHDM");
    report_map();
    if (image->virtual_base != (uintptr_t)__kernel_start)
        panic("unexpected executable address");
    boot.kernel.value = image->physical_base;
    check_reserved(boot.kernel, (uintptr_t)__kernel_end - (uintptr_t)__kernel_start);
    // console_init validated pitch * height and saved the active mode.
    boot.framebuffer = from_loader(display->address);
    check_reserved(boot.framebuffer, display->pitch * display->height);
    if (rsdp) {
        boot.rsdp = from_loader(rsdp->address);
        boot.has_rsdp = true;
        check_reserved(boot.rsdp, 1);
    }
    copy_modules(modules);
    if (mp) {
        if (!mp->cpus || mp->cpu_count > sizeof(boot.cpus) / sizeof(boot.cpus[0]))
            panic("invalid MP list");
        boot.mp_flags = mp->flags;
        boot.bsp_lapic_id = mp->bsp_lapic_id;
        boot.cpu_count = mp->cpu_count;
        for (size_t i = 0; i < mp->cpu_count; i++) {
            if (!mp->cpus[i])
                panic("missing CPU record");
            boot.cpus[i].processor_id = mp->cpus[i]->processor_id;
            boot.cpus[i].lapic_id = mp->cpus[i]->lapic_id;
        }
    }
    int result = pmm_init(&physical_memory, &boot.map);
    if (result)
        panic("frame allocator initialization failed (%d)", result);
    struct frame_stats stats = pmm_stats(&physical_memory);
    log_message(INFO, "memory", "bitmap=0x%lx pages=%zu / loader held", stats.bitmap.value,
                stats.bitmap_pages);
    log_message(INFO, "frames", "%zu free / %zu total / 4 KiB", stats.free, stats.total);
}
