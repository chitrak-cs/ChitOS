#pragma once
#include "acpi.h"

enum { SDT_HEADER = 36, SDT_LIMIT = 1024 * 1024 };
struct acpi_source {
    const uint8_t *(*map)(phys_addr address, size_t length);
    void (*unmap)(const uint8_t *data, size_t length);
};

bool acpi_discover(struct acpi_info *info, const struct acpi_source *source, phys_addr rsdp);
bool acpi_parse(struct acpi_info *info, struct acpi_table table);
