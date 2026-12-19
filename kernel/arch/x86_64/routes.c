#include "apic.h"

int irq_index(const struct irq_layout *layout, uint32_t gsi)
{
    for (size_t i = 0; i < layout->count; ++i)
        if (layout->pins[i].gsi == gsi)
            return (int)i;
    return -1;
}

// ACPI MADT INTI flags. ISA defaults are active-high, edge-triggered.
// Keep one vector per input even when controllers have gaps between ranges.
bool irq_routes(struct irq_layout *layout, const struct acpi_madt *m, const unsigned *counts)
{
    if (!m->io_count)
        return false;
    for (size_t i = 0; i < m->io_count; ++i) {
        uint32_t base = m->io[i].gsi_base;
        unsigned count = counts[i];
        // IOREGSEL is 8 bits, starting at 0x10 with two words per pin.
        if (!count || count > 120 || count - 1 > UINT32_MAX - base ||
            count > IRQ_LIMIT - IRQ_FIRST - layout->count)
            return false;
        for (unsigned pin = 0; pin < count; ++pin) {
            if (irq_index(layout, base + pin) >= 0)
                return false;
            layout->pins[layout->count++] =
                (struct irq_pin){.gsi = base + pin, .controller = i, .pin = pin};
        }
    }
    bool assigned[IRQ_LIMIT - IRQ_FIRST] = {0};
    for (size_t i = 0; i < m->nmi_count; ++i) {
        int index = irq_index(layout, m->nmis[i].gsi);
        if (index < 0 || assigned[index])
            return false;
        assigned[index] = true;
        layout->pins[index].reserved = true;
    }
    for (size_t i = 0; i < m->override_count; ++i) {
        const struct acpi_override *o = &m->overrides[i];
        int index = irq_index(layout, o->gsi);
        unsigned polarity = o->flags & 3, trigger = (o->flags >> 2) & 3;
        if (o->bus || o->irq >= 16 || layout->valid[o->irq] || index < 0 || assigned[index] ||
            o->flags > 15 || polarity == 2 || trigger == 2)
            return false;
        layout->pins[index].mode = (polarity == 3 ? APIC_LOW : 0) | (trigger == 3 ? APIC_LEVEL : 0);
        assigned[index] = true;
        layout->isa[o->irq] = o->gsi;
        layout->valid[o->irq] = true;
    }
    // An override takes precedence over an identity mapping, e.g. IRQ0 -> GSI2.
    for (unsigned i = 0; i < 16; ++i) {
        int index = irq_index(layout, i);
        if (!layout->valid[i] && index >= 0 && !assigned[index]) {
            layout->isa[i] = i;
            layout->valid[i] = true;
        }
    }
    return true;
}
