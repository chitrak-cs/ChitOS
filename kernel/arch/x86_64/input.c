#include "input.h"
#include "diag.h"
#include "early.h"
#include "io.h"
#include "irq.h"
#include "ktime.h"
#include "log.h"

// PC16550D. COM1 is already in FIFO mode with DLAB clear. The RX handler
// owns RBR. Polled output still owns THR. Neither handler logs or allocates.
enum { RBR = 0x3f8, IER = 0x3f9, MCR = 0x3fc, LSR = 0x3fd };
static void receive(void *context)
{
    (void)context;
    for (unsigned i = 0; i < 64; ++i) {
        uint8_t status = in8(LSR);
        if (!(status & 1))
            break;
        uint8_t byte = in8(RBR);
        if (status & 0x1e)
            input_error();
        else
            input_serial(byte);
    }
}

// PC/AT keyboard controller. Read status before every data/command access.
// Bound each exchange by both guest monotonic time and a polling budget.
enum { DATA = 0x60, STATUS = 0x64, OBF = 1, IBF = 2, AUX = 32, BAD = 0xc0 };
static bool ready;
static bool wait_status(bool reading, unsigned ms)
{
    uint64_t start = monotonic_ns();
    for (unsigned i = 0; i < 1000000; ++i) {
        uint8_t status = in8(STATUS);
        if (status == 0xff)
            return false;
        if (reading ? (status & OBF) : !(status & IBF))
            return !reading || !(status & (BAD | AUX));
        if (monotonic_ns() - start >= ms * NS_PER_MS)
            break;
        __asm__ volatile("pause");
    }
    return false;
}

static bool send(uint16_t port, uint8_t value)
{
    if (!wait_status(false, 50))
        return false;
    out8(port, value);
    return true;
}

static bool expect(uint8_t value, unsigned ms)
{
    return wait_status(true, ms) && in8(DATA) == value;
}

static bool config(uint8_t value)
{
    return send(STATUS, 0x60) && send(DATA, value);
}

static bool keyboard_command(uint8_t command)
{
    for (unsigned i = 0; i < 3; ++i) {
        if (!send(DATA, command) || !wait_status(true, 100))
            return false;
        uint8_t reply = in8(DATA);
        if (reply == 0xfa)
            return true;
        if (reply != 0xfe)
            break;
    }
    return false;
}

static void key_irq(void *context)
{
    (void)context;
    for (unsigned i = 0; i < 64; ++i) {
        uint8_t status = in8(STATUS);
        if (!(status & OBF))
            break;
        uint8_t byte = in8(DATA);
        if (status & AUX)
            continue;
        if ((status & BAD) || !byte || byte == 0xff)
            input_error();
        else
            input_scancode(byte);
    }
}

static bool probe(void)
{
    if (!send(STATUS, 0xad) || !send(STATUS, 0xa7))
        return false;
    for (unsigned i = 0; i < 64 && (in8(STATUS) & OBF); ++i)
        (void)in8(DATA);
    if ((in8(STATUS) & OBF) || !send(STATUS, 0x20) || !wait_status(true, 50))
        return false;
    // Disable both clocks, IRQs and translation for the controller self-test.
    // Reapply the configuration afterwards because self-test may reset it.
    uint8_t quiet = (in8(DATA) & 4) | 0x30;
    if (!config(quiet) || !send(STATUS, 0xaa) || !expect(0x55, 500) || !config(quiet) ||
        !send(STATUS, 0xab) || !expect(0, 100) || !send(STATUS, 0xae))
        return false;
    if (!keyboard_command(0xff) || !expect(0xaa, 1000) || !keyboard_command(0xf5) ||
        !keyboard_command(0xf0) || !keyboard_command(2))
        return false;
    // Translate set 2 to set 1. Consume the final ACK before transferring
    // ownership of the data port from polling to the IRQ handler.
    uint8_t translated = (quiet & ~0x10) | 0x40;
    if (!config(translated) || !keyboard_command(0xf4))
        return false;
    if (irq_request(irq_isa(1), key_irq, IRQ_START_MASKED, "PS/2", NULL))
        return false;
    if (!config(translated | 1) || irq_unmask(irq_isa(1))) {
        (void)irq_free(irq_isa(1), NULL);
        return false;
    }
    return true;
}

void input_init(void)
{
    KASSERT(interrupts_enabled());
    KASSERT(!irq_request(irq_isa(4), receive, IRQ_START_MASKED, "COM1", NULL));
    out8(MCR, in8(MCR) | 8); // OUT2 drives the PC interrupt line.
    KASSERT(!irq_unmask(irq_isa(4)));
    out8(IER, 1);
    ready = probe();
    if (!ready) {
        (void)send(STATUS, 0xad);
        log_message(WARN, "input", "no PS/2 controller or keyboard, serial only");
    } else {
        log_message(INFO, "input", "COM1 IRQ4 + PS/2 IRQ1, translated set 1");
    }
}

bool keyboard_ready(void)
{
    return ready;
}

void keyboard_reset_system(void)
{
    // Pulse the controller's reset output. Only reached by an explicit command.
    if (ready && send(STATUS, 0xfe))
        (void)delay_ns(100 * NS_PER_MS);
}
