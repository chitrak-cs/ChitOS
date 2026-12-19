#include "log.h"
#include "early.h"
#include "format.h"

// Disable interrupts before taking the lock. The lock protects the sink list and history. Panic
// bypasses it so faults inside a sink cannot deadlock on normal log output.
static char history[4096];
static size_t head, count;
static sink_fn sinks[3];
static unsigned nsinks;
static bool busy;
static uint64_t (*timestamp_ms)(void);

static bool lock(void)
{
    bool enabled = irq_save();
    while (__atomic_test_and_set(&busy, __ATOMIC_ACQUIRE)) {
    }
    return enabled;
}

static void unlock(bool enabled)
{
    __atomic_clear(&busy, __ATOMIC_RELEASE);
    irq_restore(enabled);
}

void log_set_clock(uint64_t (*read_ms)(void))
{
    bool enabled = lock();
    timestamp_ms = read_ms;
    unlock(enabled);
}

bool log_register(sink_fn sink)
{
    if (!sink)
        return false;
    bool enabled = lock();
    bool ok = nsinks < sizeof(sinks) / sizeof(sinks[0]);
    for (unsigned i = 0; i < nsinks; i++)
        if (sinks[i] == sink)
            ok = false;
    if (ok)
        sinks[nsinks++] = sink;
    unlock(enabled);
    return ok;
}

void log_dump(sink_fn sink)
{
    bool enabled = lock();
    for (size_t i = 0; i < count; i++) {
        char s[] = {history[(head + sizeof(history) - count + i) % sizeof(history)], 0};
        sink(s);
    }
    unlock(enabled);
}

// One foreground consumer. Copy under the lock and replay outside it so a
// slow display does not stall receive IRQs or feed the history back into itself.
void log_replay(void)
{
    static char snapshot[sizeof(history) + 1];
    bool enabled = lock();
    for (size_t i = 0; i < count; ++i)
        snapshot[i] = history[(head + sizeof(history) - count + i) % sizeof(history)];
    snapshot[count] = 0;
    unlock(enabled);
    for (unsigned i = 0; i < nsinks; ++i)
        sinks[i](snapshot);
}

struct chunk {
    char text[128];
    size_t n;
    bool emergency;
};

static void flush(struct chunk *chunk)
{
    if (!chunk->n)
        return;
    chunk->text[chunk->n] = 0;
    for (unsigned i = 0; i < nsinks; i++)
        sinks[i](chunk->text);
    chunk->n = 0;
}

static void emit(char c, void *context)
{
    struct chunk *chunk = context;
    if (!chunk->emergency) {
        history[head] = c;
        head = (head + 1) % sizeof(history);
        if (count < sizeof(history))
            ++count;
    }
    chunk->text[chunk->n++] = c;
    if (chunk->n == sizeof(chunk->text) - 1)
        flush(chunk);
}

static void send(bool emergency, const char *fmt, va_list ap)
{
    struct chunk chunk = {.emergency = emergency};
    kvformat(emit, &chunk, fmt, ap);
    flush(&chunk);
}

static void write_locked(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    send(false, fmt, ap);
    va_end(ap);
}

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    bool enabled = lock();
    send(false, fmt, ap);
    unlock(enabled);
    va_end(ap);
}

void log_message(enum level level, const char *tag, const char *fmt, ...)
{
    static const char *const labels[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    va_list ap;
    va_start(ap, fmt);
    bool enabled = lock();
    if (timestamp_ms) {
        uint64_t ms = timestamp_ms();
        write_locked("[%02lu.%03lu] ", ms / 1000, ms % 1000);
    } else {
        write_locked("[--.---] ");
    }
    write_locked("%-5s  %-8s  ", labels[level], tag);
    send(false, fmt, ap);
    write_locked("\r\n");
    unlock(enabled);
    va_end(ap);
}

void emergency_vprintf(const char *fmt, va_list ap)
{
    send(true, fmt, ap);
}

void emergency_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emergency_vprintf(fmt, ap);
    va_end(ap);
}
