#pragma once
#include "bootmem.h"

// Immutable after boot. Raw views are borrowed read-only mappings of reserved
// firmware memory. The bootstrap CPU owns discovery, with interrupts disabled.
struct acpi_table {
    const uint8_t *data;
    size_t length;
};
struct acpi_gas {
    uint8_t space, width, offset, access;
    uint64_t address;
};
struct acpi_cpu {
    uint32_t uid, id, flags;
    bool x2;
};
struct acpi_ioapic {
    uint8_t id;
    uint32_t address, gsi_base;
};
struct acpi_override {
    uint8_t bus, irq;
    uint32_t gsi;
    uint16_t flags;
};
struct acpi_nmi {
    uint32_t gsi;
    uint16_t flags;
};
struct acpi_local_nmi {
    uint32_t uid;
    uint16_t flags;
    uint8_t lint;
    bool x2;
};
struct acpi_madt {
    uint64_t lapic;
    uint32_t flags;
    size_t cpu_count, enabled, io_count, override_count, nmi_count, local_count;
    struct acpi_cpu cpus[256];
    struct acpi_ioapic io[16];
    struct acpi_override overrides[32];
    struct acpi_nmi nmis[32];
    struct acpi_local_nmi local[256];
};
struct acpi_fadt {
    uint16_t sci;
    uint8_t century, reset_value, timer_bits;
    struct acpi_gas reset, timer;
};
struct acpi_hpet {
    uint32_t id;
    struct acpi_gas base;
    uint8_t number, protection;
    uint16_t minimum_tick;
};
struct acpi_ecam {
    uint64_t base;
    uint16_t segment;
    uint8_t first, last;
};
struct acpi_info {
    uint8_t revision;
    size_t count;
    struct acpi_table tables[96];
    struct acpi_madt madt;
    struct acpi_fadt fadt;
    struct acpi_hpet hpet;
    struct acpi_ecam windows[32];
    size_t window_count;
};

void acpi_init(void);
const struct acpi_info *acpi_platform(void);
const struct acpi_table *acpi_find(const struct acpi_info *info, const char signature[4],
                                   size_t index);
