#include "boot.h"
#include "diag.h"
#include "heap.h"
#include "log.h"
#include "parse.h"
#include "pmm.h"
#include "string.h"
#include "vm.h"

// q35 contract for the emulator tests. Discovery itself allows other layouts.
KTEST(acpi_topology, "acpi", false)
{
    const struct acpi_info *info = acpi_platform();
    const struct acpi_madt *m = &info->madt;
    KASSERT(boot.cpu_count && m->enabled == boot.cpu_count);
    for (size_t i = 0; i < m->cpu_count; ++i) {
        if (!(m->cpus[i].flags & 1))
            continue;
        size_t matches = 0;
        for (size_t j = 0; j < boot.cpu_count; ++j)
            matches += m->cpus[i].id == boot.cpus[j].lapic_id;
        KASSERT(matches == 1);
    }
    KASSERT(m->lapic && m->io_count == 1 && m->io[0].address && !m->io[0].gsi_base);
    size_t routes = 0;
    for (size_t i = 0; i < m->override_count; i++) {
        const struct acpi_override *o = &m->overrides[i];
        if (!o->bus && !o->irq) {
            KASSERT(o->gsi == 2);
            ++routes;
        }
    }
    KASSERT(routes == 1 && info->hpet.base.address && info->window_count);
    KASSERT(info->fadt.timer.address && info->fadt.sci && info->fadt.reset.address);
    KASSERT(acpi_find(info, "HPET", 0) && acpi_find(info, "MCFG", 0));
    for (size_t i = 0; i < info->count; i++) {
        const struct acpi_table *table = &info->tables[i];
        uintptr_t first = (uintptr_t)table->data;
        KASSERT(first >= VM_BASE && first < VM_END && table->length <= VM_END - first);
        for (uintptr_t page = first - first % PAGE_SIZE; page < first + table->length;
             page += PAGE_SIZE) {
            struct translation t;
            KASSERT(!vm_translate((virt_addr){page}, &t));
            KASSERT(t.flags == (VM_READ | VM_WB) && t.size == PAGE_SIZE);
        }
    }
    kprintf("ACPI topology matches Limine, read-only NX tables verified\r\n");
}

KTEST(acpi_corrupt, "acpi", false)
{
    const struct acpi_table *original = acpi_find(acpi_platform(), "APIC", 0);
    KASSERT(original && original->length >= 46);
    size_t baseline = pmm_stats(&physical_memory).free;
    struct acpi_info *scratch = kmalloc(sizeof(*scratch), KM_SLEEP);
    uint8_t *copy = kmalloc(original->length, KM_SLEEP);
    KASSERT(copy && scratch);
    memcpy(copy, original->data, original->length);
    struct acpi_table table = {copy, original->length};
    memset(scratch, 0, sizeof(*scratch));
    KASSERT(acpi_parse(scratch, table));
    memset(scratch, 0, sizeof(*scratch));
    copy[9] ^= 1;
    KASSERT(!acpi_parse(scratch, table));
    copy[9] ^= 1;
    // Preserve the checksum while making the first record impossible to advance.
    copy[9] += copy[45];
    copy[45] = 0;
    memset(scratch, 0, sizeof(*scratch));
    KASSERT(!acpi_parse(scratch, table));
    memset(scratch, 0, sizeof(*scratch));
    KASSERT(acpi_parse(scratch, *original));
    kfree(copy);
    kfree(scratch);
    KASSERT(pmm_stats(&physical_memory).free == baseline);
    kprintf("ACPI rejected bad checksum and zero length, original MADT intact\r\n");
}
