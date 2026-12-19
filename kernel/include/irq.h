#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Exclusive BSP ownership. Driver keeps name and context live until successful
// free. Quiesce the device before release. Handler runs with IF clear and must
// acknowledge its device before returning. The dispatcher owns LAPIC EOI.
struct irq_source {
    uint32_t number;
    bool isa;
};

static inline struct irq_source irq_isa(uint32_t irq)
{
    return (struct irq_source){irq, true};
}

static inline struct irq_source irq_gsi(uint32_t gsi)
{
    return (struct irq_source){gsi, false};
}

typedef void (*irq_handler)(void *context);
enum { IRQ_START_MASKED = 1 };
enum { IRQ_ENOENT = 2, IRQ_EBUSY = 16, IRQ_EINVAL = 22 };
struct irq_stats {
    const char *name;
    uint64_t calls, stray;
    uint32_t gsi;
    uint8_t vector;
    bool masked, active_low, level;
};

void irq_init(void);
int irq_request(struct irq_source source, irq_handler handler, unsigned flags, const char *name,
                void *context);
int irq_free(struct irq_source source, void *context);
int irq_mask(struct irq_source source);
int irq_unmask(struct irq_source source);
bool irq_at(size_t index, struct irq_stats *out);
int irq_query(struct irq_source source, struct irq_stats *out);

struct irq_totals {
    uint64_t eois, spurious, errors;
    uint32_t last_error;
};
struct irq_totals irq_totals(void);
