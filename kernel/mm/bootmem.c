#include "bootmem.h"

// Protocol 877c2d4, Memory Map Feature. Only usable and loader-reclaimable
// entries have guaranteed page alignment and exclusion from all other ranges.
static bool exclusive(uint64_t type)
{
    return type == LIMINE_MEMMAP_USABLE || type == LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE;
}

static bool mapped(uint64_t type)
{
    return exclusive(type) || type == LIMINE_MEMMAP_EXECUTABLE_AND_MODULES ||
           type == LIMINE_MEMMAP_FRAMEBUFFER || type == LIMINE_MEMMAP_RESERVED_MAPPED ||
           type == LIMINE_MEMMAP_ACPI_RECLAIMABLE || type == LIMINE_MEMMAP_ACPI_NVS;
}

bool boot_map_copy(struct boot_map *map, const struct limine_memmap_response *source,
                   virt_addr hhdm)
{
    map->count = 0;
    if (!source || !source->entries || !source->entry_count || source->entry_count > MAP_LIMIT ||
        !hhdm.value || hhdm.value % PAGE_SIZE)
        return false;

    uint64_t high = 0, exclusive_end = 0;
    for (size_t i = 0; i < source->entry_count; ++i) {
        if (!source->entries[i])
            return false;
        struct limine_memmap_entry e = *source->entries[i];
        if (!e.length || e.length > UINT64_MAX - e.base ||
            (i && e.base < map->entries[i - 1].base) || e.base < exclusive_end)
            return false;
        uint64_t end = e.base + e.length;
        if (mapped(e.type) && end - 1 > UINTPTR_MAX - hhdm.value)
            return false;
        if (exclusive(e.type)) {
            if (e.base < high || (e.base | e.length) % PAGE_SIZE)
                return false;
            exclusive_end = end;
        }
        if (end > high)
            high = end;
        map->entries[i] = e;
    }
    map->hhdm = hhdm;
    map->count = source->entry_count;
    return true;
}

// Address translation only. A mapping does not confer ownership or write access.
bool hhdm_virtual(const struct boot_map *map, phys_addr pa, virt_addr *va)
{
    for (size_t i = 0; i < map->count; ++i) {
        const struct limine_memmap_entry *e = &map->entries[i];
        if (e->base > pa.value)
            break;
        if (pa.value - e->base < e->length && mapped(e->type)) {
            va->value = map->hhdm.value + pa.value;
            return true;
        }
    }
    return false;
}

bool hhdm_physical(const struct boot_map *map, virt_addr va, phys_addr *pa)
{
    if (va.value < map->hhdm.value)
        return false;
    phys_addr candidate = {va.value - map->hhdm.value};
    virt_addr check;
    if (!hhdm_virtual(map, candidate, &check) || check.value != va.value)
        return false;
    *pa = candidate;
    return true;
}
