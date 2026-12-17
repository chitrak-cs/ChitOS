#include "../../kernel/acpi/parse.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Deliberately misaligned mock firmware. No host ACPI or physical memory.
enum { RSDP = 1, ROOT = 51, MADT = 201, FADT = 401, SSDT0 = 701, SSDT1 = 801 };
static uint8_t rom[1024];
static struct acpi_info info;
static size_t views, calls, fail_at;
static uint64_t origin;

static const uint8_t *map(phys_addr pa, size_t bytes)
{
    ++calls;
    uint64_t offset = pa.value - origin;
    if (calls == fail_at || offset >= sizeof(rom) || bytes > sizeof(rom) - offset)
        return NULL;
    views++;
    return rom + offset;
}

static void unmap(const uint8_t *data, size_t bytes)
{
    assert(views && data >= rom && bytes <= (size_t)(rom + sizeof(rom) - data));
    views--;
}

static const struct acpi_source source = {map, unmap};

static void put(uint8_t *dest, uint64_t value, size_t bytes)
{
    memcpy(dest, &value, bytes);
}

static void fix(uint8_t *p, size_t len, size_t offset)
{
    p[offset] = 0;
    uint8_t sum = 0;
    for (size_t i = 0; i < len; i++)
        sum += p[i];
    p[offset] = (uint8_t)(0 - sum);
}

static struct acpi_table seal(uint8_t *p, size_t len)
{
    put(p + 4, len, 4);
    fix(p, len, 9);
    return (struct acpi_table){p, len};
}

static void build(bool extended)
{
    memset(rom, 0, sizeof(rom));
    origin = extended ? 0x100000000UL : 0;
    size_t width = extended ? 8 : 4;
    uint8_t *r = rom + RSDP, *root = rom + ROOT;
    memcpy(r, "RSD PTR ", 8);
    r[15] = extended ? 2 : 0;
    put(r + 16, extended ? 0xdeadbeef : ROOT, 4);
    fix(r, 20, 8);
    if (extended) {
        put(r + 20, 36, 4);
        put(r + 24, origin + ROOT, 8);
        fix(r, 36, 32);
    }
    memcpy(root, extended ? "XSDT" : "RSDT", 4);
    const unsigned entries[] = {MADT, FADT, SSDT0, SSDT1};
    for (size_t i = 0; i < 4; ++i)
        put(root + 36 + i * width, origin + entries[i], width);
    seal(root, 36 + 4 * width);
    uint8_t *m = rom + MADT;
    memcpy(m, "APIC", 4);
    put(m + 36, 0xfee00000, 4);
    const uint8_t records[] = {
        0,   8,    4,    3,    2,    0,  0, 0, // Disabled but online capable
        253, 3,    99,                         // Unknown entry
        9,   16,   0,    0,    0x23, 1,  0, 0,  1,  0,  0,   0,  42, 0, 0, 0,  1, 12, 2,
        0,   0,    0,    0xc0, 0xfe, 24, 0, 0,  0,  2,  10,  0,  0,  2, 0, 0,  0, 13, 0,
        3,   8,    5,    0,    19,   0,  0, 0,  4,  6,  255, 5,  0,  1, 5, 12, 0, 0,  0,
        0,   0xe0, 0xfe, 1,    0,    0,  0, 10, 12, 13, 0,   42, 0,  0, 0, 1,  0, 0,  0};
    memcpy(m + 44, records, sizeof(records));
    seal(m, 44 + sizeof(records));
    uint8_t *f = rom + FADT;
    memcpy(f, "FACP", 4);
    f[46] = 9;
    f[108] = 0x32;
    put(f + 76, 0x608, 4);
    f[91] = 4;
    if (extended) {
        put(f + 112, 0x500, 4);
        f[116] = 1;
        f[117] = 8;
        put(f + 120, 0xcf9, 8);
        f[128] = 6;
        f[209] = 32;
        put(f + 212, 0x100000100UL, 8);
    }
    seal(f, extended ? 220 : 116);
    memcpy(rom + SSDT0, "SSDT", 4);
    memcpy(rom + SSDT1, "SSDT", 4);
    seal(rom + SSDT0, 36);
    seal(rom + SSDT1, 37);
}

static bool discover(void)
{
    calls = 0;
    assert(!views);
    bool ok = acpi_discover(&info, &source, (phys_addr){origin + RSDP});
    if (!ok)
        assert(!info.count && !views && !info.madt.cpu_count);
    return ok;
}

static void catalog(bool extended)
{
    build(extended);
    assert(discover() && views == 4 && info.count == 4 && info.revision == (extended ? 2 : 0));
    assert(acpi_find(&info, "SSDT", 0)->data == rom + SSDT0);
    assert(acpi_find(&info, "SSDT", 1)->data == rom + SSDT1);
    assert(!acpi_find(&info, "SSDT", 2) && !acpi_find(&info, "NONE", 0));
    struct acpi_madt *m = &info.madt;
    assert(m->cpu_count == 2 && m->enabled == 1 && m->cpus[0].flags == 2 && !m->cpus[0].x2);
    assert(m->cpus[1].uid == 42 && m->cpus[1].id == 0x123 && m->cpus[1].x2);
    assert(m->lapic == 0x1fee00000UL && m->io_count == 1 && m->io[0].address == 0xfec00000);
    assert(m->io[0].gsi_base == 24 && m->override_count == 1 && m->overrides[0].gsi == 2);
    assert(m->overrides[0].flags == 13 && m->nmi_count == 1 && m->nmis[0].gsi == 19);
    assert(m->local_count == 2 && m->local[0].lint == 1 && m->local[1].uid == 42 && m->local[1].x2);
    assert(info.fadt.sci == 9 && info.fadt.century == 0x32);
    assert(info.fadt.timer.address == (extended ? 0x100000100UL : 0x608));
    assert(info.fadt.timer_bits == (extended ? 32 : 24));
    assert(info.fadt.reset.address == (extended ? 0xcf9 : 0));
    for (size_t i = 0; i < info.count; i++)
        unmap(info.tables[i].data, info.tables[i].length);
    size_t count = calls;
    for (fail_at = 1; fail_at <= count; fail_at++)
        assert(!discover());
    fail_at = 0;
}

static void corrupt(void)
{
    const unsigned damage[] = {RSDP + 8, RSDP + 32, ROOT + 9, MADT + 9, FADT + 9, SSDT1 + 36};
    for (size_t i = 0; i < sizeof(damage) / sizeof(damage[0]); i++) {
        build(true);
        rom[damage[i]] ^= 1;
        assert(!discover());
    }
    build(false);
    rom[RSDP] = 'X';
    fix(rom + RSDP, 20, 8);
    assert(!discover());
    build(true);
    put(rom + RSDP + 20, 35, 4);
    assert(!discover());
    build(true);
    put(rom + RSDP + 24, 0, 8);
    fix(rom + RSDP, 36, 32);
    assert(!discover());
    build(true);
    seal(rom + ROOT, 67);
    assert(!discover());
    build(true);
    put(rom + ROOT + 36, UINT64_MAX, 8);
    seal(rom + ROOT, 68);
    assert(!discover());
    build(true);
    put(rom + SSDT1 + 4, SDT_LIMIT + 1, 4);
    assert(!discover());
    for (unsigned len = 0; len < 9; len++) {
        build(true);
        rom[MADT + 45] = (uint8_t)len;
        seal(rom + MADT, 53);
        assert(!discover());
    }
    build(true);
    seal(rom + MADT, 45);
    assert(!discover());
    build(true);
    seal(rom + FADT, 128);
    assert(!discover());
}

static void limits(void)
{
    // A checksum alone must never allow a partial record or a stalled cursor.
    const unsigned lengths[] = {8, 12, 10, 8, 6, 12, 0, 0, 0, 16, 12};
    uint8_t data[44 + 257 * 8] = {0};
    memcpy(data, "APIC", 4);
    for (unsigned type = 0; type < sizeof(lengths) / sizeof(lengths[0]); ++type) {
        data[44] = type;
        for (unsigned len = 0; len < lengths[type]; ++len) {
            data[45] = len;
            memset(&info, 0, sizeof(info));
            assert(!acpi_parse(&info, seal(data, 44 + lengths[type])));
        }
    }
    memset(data + 44, 0, sizeof(data) - 44);
    for (unsigned i = 0; i < 257; ++i)
        data[45 + 8 * i] = 8;
    memset(&info, 0, sizeof(info));
    assert(acpi_parse(&info, seal(data, 44 + 256 * 8)));
    assert(info.madt.cpu_count == 256 && !info.madt.enabled);
    memset(&info, 0, sizeof(info));
    assert(!acpi_parse(&info, seal(data, sizeof(data))));
    memset(&info, 0, sizeof(info));
    data[48] = data[56] = 1;
    assert(!acpi_parse(&info, seal(data, 60)));
    memset(&info, 0, sizeof(info));
}

static void devices(void)
{
    uint8_t data[80] = {0};
    memcpy(data, "HPET", 4);
    put(data + 36, 0x8086a201, 4);
    put(data + 44, 0xfed00000, 8);
    data[52] = 3;
    put(data + 53, 512, 2);
    data[55] = 2;
    assert(!acpi_parse(&info, seal(data, 55)));
    assert(acpi_parse(&info, seal(data, 56)));
    assert(info.hpet.base.address == 0xfed00000 && info.hpet.minimum_tick == 512 &&
           info.hpet.number == 3 && info.hpet.protection == 2);
    memset(data, 0, sizeof(data));
    memcpy(data, "MCFG", 4);
    put(data + 44, 0xe0000000, 8);
    data[55] = 127;
    put(data + 60, 0x100000000UL, 8);
    data[70] = 128;
    data[71] = 255;
    assert(!acpi_parse(&info, seal(data, 59)));
    assert(acpi_parse(&info, seal(data, 76)));
    assert(info.window_count == 2 && info.windows[1].base == 0x100000000UL);
    info.window_count = 0;
    data[70] = 127;
    assert(!acpi_parse(&info, seal(data, 76)));
    info.window_count = 0;
    data[54] = 128;
    assert(!acpi_parse(&info, seal(data, 60)));
}

int main(void)
{
    catalog(false);
    catalog(true);
    corrupt();
    limits();
    devices();
    puts("PASS  ACPI roots, indexed SSDTs, MADT variants, FADT, HPET, MCFG and rollback");
}
