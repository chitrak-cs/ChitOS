#pragma once
#include "acpi.h"

// 0x20..2f park the PIC. Leave 0xf1..fd for local interrupts and IPIs.
enum {
    IRQ_FIRST = 0x30,
    IRQ_LIMIT = 0xf0,
    LAPIC_TIMER = 0xf0,
    LAPIC_ERROR = 0xfe,
    LAPIC_SPURIOUS = 0xff
};
enum { APIC_LOW = 1u << 13, APIC_LEVEL = 1u << 15, APIC_MASK = 1u << 16 };

struct irq_pin {
    uint32_t gsi, mode;
    uint8_t controller, pin;
    bool reserved;
};
struct irq_layout {
    size_t count;
    struct irq_pin pins[IRQ_LIMIT - IRQ_FIRST];
    uint32_t isa[16];
    bool valid[16];
};

// Caller supplies fresh storage. Discard on failure. Index determines vector.
bool irq_routes(struct irq_layout *layout, const struct acpi_madt *m, const unsigned *counts);
int irq_index(const struct irq_layout *layout, uint32_t gsi);

// Only the bootstrap CPU with IF clear may touch the controller registers.
uint32_t lapic_start(uint64_t address);
bool lapic_in_service(uint8_t vector);
bool lapic_pending(uint8_t vector);
void lapic_eoi(void);
uint32_t lapic_error(void);
void lapic_measure_start(void);
uint32_t lapic_measure_stop(void);
void lapic_periodic(uint32_t count);
void lapic_timer_mask(bool masked);
