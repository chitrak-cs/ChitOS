#include "apic.h"
#include "diag.h"
#include "early.h"
#include "io.h"
#include "irq.h"
#include "log.h"

static void unexpected(void *context)
{
    (void)context;
    panic("unexpected idle IRQ");
}

KTEST(irq_contract, "irq", false)
{
    struct irq_stats s;
    KASSERT(!interrupts_enabled() && in8(0x21) == 255 && in8(0xa1) == 255);
    for (unsigned i = 0; i < 24; ++i) {
        KASSERT(!irq_query(irq_gsi(i), &s));
        KASSERT(s.masked && !s.calls && !s.stray && !s.name && s.vector == IRQ_FIRST + i);
        KASSERT(!s.active_low && s.level == (i == 5 || i == 9 || i == 10 || i == 11));
    }
    struct irq_source timer = irq_isa(0), pin = irq_gsi(2);
    KASSERT(!irq_query(timer, &s) && s.gsi == 2 && s.vector == 0x32);
    KASSERT(irq_query(irq_isa(2), &s) == -IRQ_ENOENT);
    KASSERT(irq_query(irq_isa(16), &s) == -IRQ_EINVAL);
    KASSERT(irq_query(irq_gsi(24), &s) == -IRQ_ENOENT);
    KASSERT(irq_unmask(timer) == -IRQ_ENOENT);
    KASSERT(irq_request(timer, NULL, 0, "bad", NULL) == -IRQ_EINVAL);
    KASSERT(irq_request(timer, unexpected, 2, "bad", NULL) == -IRQ_EINVAL);
    KASSERT(!irq_request(timer, unexpected, IRQ_START_MASKED, "timer", &s));
    KASSERT(irq_request(pin, unexpected, 0, "duplicate", NULL) == -IRQ_EBUSY);
    KASSERT(irq_free(pin, NULL) == -IRQ_ENOENT);
    KASSERT(!irq_query(pin, &s) && s.masked && s.name);
    KASSERT(!irq_free(timer, &s) && irq_free(timer, &s) == -IRQ_ENOENT);
    KASSERT(!interrupts_enabled());
    irq_restore(true);
    kprintf("IRQ PIC masked, 24 routes verified, IRQ0=GSI2, ownership verified\r\n");
    KASSERT(interrupts_enabled());
    struct irq_totals before = irq_totals();
    // Software entry through the real gate exercises the no-EOI path.
    __asm__ volatile("int $0xff" ::: "memory", "cc");
    struct irq_totals after = irq_totals();
    KASSERT(after.spurious == before.spurious + 1 && after.eois == before.eois && !after.errors);
    KASSERT(interrupts_enabled());
    kprintf("IRQ spurious=1 eoi=0 IF restored\r\n");
}

// PC16550D register set and interrupt identification table. Borrow COM1 only
// inside this test. No logging while the transmitter-empty interrupt is armed.
enum { IER = 0x3f9, IIR = 0x3fa, MCR = 0x3fc, LSR = 0x3fd, THRE = 2 };
struct probe {
    volatile unsigned hits;
    uint8_t vector;
};

static void transmitter(void *context)
{
    struct probe *p = context;
    uint8_t cause = in8(IIR);
    out8(IER, 0);
    KASSERT((cause & 15) == THRE && !interrupts_enabled());
    KASSERT(lapic_in_service(p->vector));
    // An EOI on this nested spurious entry would retire the outer IRQ early.
    __asm__ volatile("int $0xff" ::: "memory", "cc");
    KASSERT(lapic_in_service(p->vector));
    KASSERT(irq_free(irq_isa(4), p) == -IRQ_EBUSY);
    p->hits++;
}

static void pulse(struct probe *p, unsigned expected, bool masked)
{
    KASSERT(in8(LSR) & 0x20);
    out8(IER, THRE);
    // Limit the wait in port reads until a monotonic clock exists.
    for (unsigned i = 0; i < 10000 && (masked || p->hits != expected); ++i)
        (void)in8(LSR);
    if (masked) {
        KASSERT((in8(IIR) & 15) == THRE);
        out8(IER, 0);
    }
    KASSERT(p->hits == expected && !lapic_in_service(p->vector));
    KASSERT(!lapic_pending(p->vector) && interrupts_enabled());
}

KTEST(irq_delivery, "irq", false)
{
    struct irq_stats s;
    struct irq_source uart = irq_isa(4), idle = irq_gsi(23);
    KASSERT(!irq_query(uart, &s) && s.gsi == 4 && s.masked);
    struct probe p = {.vector = s.vector};
    struct irq_totals before = irq_totals();
    uint8_t modem = in8(MCR);
    KASSERT(!in8(IER));
    out8(MCR, modem | 8); // OUT2 gates the PC's UART interrupt output.
    KASSERT(!irq_request(idle, unexpected, 0, "idle", NULL));
    KASSERT(!irq_request(uart, transmitter, IRQ_START_MASKED, "COM1", &p));
    irq_restore(true);
    pulse(&p, 0, true);
    KASSERT(!irq_unmask(uart));
    pulse(&p, 1, false);
    KASSERT(!irq_mask(uart));
    pulse(&p, 1, true);
    KASSERT(!irq_unmask(uart));
    pulse(&p, 2, false);
    KASSERT(!irq_query(idle, &s) && !s.masked && !s.calls && !s.stray);
    KASSERT(!irq_free(idle, NULL) && !irq_free(uart, &p));
    out8(MCR, modem);
    KASSERT(!irq_query(uart, &s) && s.masked && !s.name && s.calls == 2 && !s.stray);
    struct irq_totals after = irq_totals();
    KASSERT(after.eois == before.eois + 2 && after.spurious == before.spurious + 2);
    KASSERT(!after.errors && interrupts_enabled());
    kprintf("IRQ COM1 hits=0,1,1,2 eoi=2 nested_spurious=2 idle=0 released=1\r\n");
}
