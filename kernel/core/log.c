#include "log.h"
#include "format.h"

// Boot only, IF clear. The lock protects the sink list and history. Panic
// bypasses it so faults inside a sink cannot deadlock on normal log output.
static char history[4096];
static size_t head, count;
static sink_fn sinks[3];
static unsigned nsinks;
static bool busy;

static void lock(void)
{
    while (__atomic_test_and_set(&busy, __ATOMIC_ACQUIRE)) {
    }
}

static void unlock(void)
{
    __atomic_clear(&busy, __ATOMIC_RELEASE);
}

bool log_register(sink_fn sink)
{
    if (!sink)
        return false;
    lock();
    bool ok = nsinks < sizeof(sinks) / sizeof(sinks[0]);
    for (unsigned i = 0; i < nsinks; i++)
        if (sinks[i] == sink)
            ok = false;
    if (ok)
        sinks[nsinks++] = sink;
    unlock();
    return ok;
}

void log_dump(sink_fn sink)
{
    lock();
    for (size_t i = 0; i < count; i++) {
        char s[] = {history[(head + sizeof(history) - count + i) % sizeof(history)], 0};
        sink(s);
    }
    unlock();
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
    lock();
    send(false, fmt, ap);
    unlock();
    va_end(ap);
}

void log_message(enum level level, const char *tag, const char *fmt, ...)
{
    static const char *const labels[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    va_list ap;
    va_start(ap, fmt);
    lock();
    write_locked("[--.---] %-5s  %-8s  ", labels[level], tag);
    send(false, fmt, ap);
    write_locked("\r\n");
    unlock();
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
