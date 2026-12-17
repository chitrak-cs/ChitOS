#include "parse.h"
#include "string.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

// ACPI 6.5-A, chapter 5. Firmware fields are little endian and often
// unaligned (notably XSDT entries at offset 36). ChitOS targets x86-64.
static uint16_t u16(const uint8_t *p)
{
    uint16_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static uint32_t u32(const uint8_t *p)
{
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static uint64_t u64(const uint8_t *p)
{
    uint64_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static bool checksum(const uint8_t *p, size_t length)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < length; i++)
        sum += p[i];
    return sum == 0;
}

static bool valid(struct acpi_table t)
{
    return t.data && t.length >= SDT_HEADER && t.length <= SDT_LIMIT &&
           u32(t.data + 4) == t.length && checksum(t.data, t.length);
}

const struct acpi_table *acpi_find(const struct acpi_info *info, const char signature[4],
                                   size_t index)
{
    for (size_t i = 0; i < info->count; i++) {
        if (!memcmp(info->tables[i].data, signature, 4)) {
            if (!index)
                return &info->tables[i];
            --index;
        }
    }
    return NULL;
}

// ACPI 6.5-A §5.2.12. Keep disabled CPUs and the raw polarity/trigger bits.
static bool parse_madt(struct acpi_madt *m, struct acpi_table t)
{
    if (t.length < 44)
        return false;
    m->lapic = u32(t.data + 36);
    m->flags = u32(t.data + 40);
    bool overridden = false;
    for (size_t pos = 44; pos < t.length;) {
        const uint8_t *p = t.data + pos;
        if (t.length - pos < 2 || p[1] < 2 || p[1] > t.length - pos)
            return false;
        size_t len = p[1];
        switch (p[0]) {
        case 0:
        case 9: {
            bool x2 = p[0] == 9;
            if (len < (x2 ? 16 : 8) || m->cpu_count == COUNT(m->cpus))
                return false;
            struct acpi_cpu cpu = {.uid = x2 ? u32(p + 12) : p[2],
                                   .id = x2 ? u32(p + 4) : p[3],
                                   .flags = u32(p + (x2 ? 8 : 4)),
                                   .x2 = x2};
            if (cpu.flags & 1) {
                for (size_t i = 0; i < m->cpu_count; i++)
                    if ((m->cpus[i].flags & 1) && m->cpus[i].id == cpu.id)
                        return false;
                m->enabled++;
            }
            m->cpus[m->cpu_count++] = cpu;
            break;
        }
        case 1:
            if (len < 12 || m->io_count == COUNT(m->io))
                return false;
            m->io[m->io_count++] = (struct acpi_ioapic){p[2], u32(p + 4), u32(p + 8)};
            break;
        case 2:
            if (len < 10 || m->override_count == COUNT(m->overrides))
                return false;
            m->overrides[m->override_count++] =
                (struct acpi_override){p[2], p[3], u32(p + 4), u16(p + 8)};
            break;
        case 3:
            if (len < 8 || m->nmi_count == COUNT(m->nmis))
                return false;
            m->nmis[m->nmi_count++] = (struct acpi_nmi){u32(p + 4), u16(p + 2)};
            break;
        case 4:
        case 10: {
            bool x2 = p[0] == 10;
            if (len < (x2 ? 12 : 6) || m->local_count == COUNT(m->local))
                return false;
            m->local[m->local_count++] = (struct acpi_local_nmi){
                x2 ? u32(p + 4) : p[2], u16(p + (x2 ? 2 : 3)), p[x2 ? 8 : 5], x2};
            break;
        }
        case 5:
            if (len < 12 || overridden)
                return false;
            overridden = true;
            m->lapic = u64(p + 4);
            break;
        default:
            break;
        }
        pos += len;
    }
    return true;
}

static struct acpi_gas gas(const uint8_t *p)
{
    return (struct acpi_gas){p[0], p[1], p[2], p[3], u64(p + 4)};
}

// ACPI 6.5-A §5.2.9. Honor the actual length of each revision. X_PM_TMR_BLK
// takes precedence over the legacy I/O port when present and populated.
static bool parse_fadt(struct acpi_fadt *f, struct acpi_table t)
{
    if (t.length < 116)
        return false;
    const uint8_t *p = t.data;
    f->sci = u16(p + 46);
    f->century = p[108];
    uint32_t flags = u32(p + 112);
    if (flags & (1u << 10)) {
        if (t.length < 129)
            return false;
        f->reset = gas(p + 116);
        f->reset_value = p[128];
    }
    if (flags & (1u << 20))
        return true; // Hardware-reduced ACPI omits fixed timer registers.
    if (t.length >= 220)
        f->timer = gas(p + 208);
    if (!f->timer.address && u32(p + 76))
        f->timer = (struct acpi_gas){1, 32, 0, 0, u32(p + 76)};
    if (f->timer.address) {
        if (p[91] != 4)
            return false;
        f->timer_bits = flags & (1u << 8) ? 32 : 24;
    }
    return true;
}

// PCI Firmware Specification, MCFG. One 16-byte allocation per bus interval.
static bool parse_mcfg(struct acpi_info *info, struct acpi_table t)
{
    if (t.length < 60 || (t.length - 44) % 16)
        return false;
    for (size_t pos = 44; pos < t.length; pos += 16) {
        const uint8_t *p = t.data + pos;
        struct acpi_ecam w = {u64(p), u16(p + 8), p[10], p[11]};
        if (w.first > w.last || info->window_count == COUNT(info->windows) || (w.base & 0xfffff) ||
            w.base > UINT64_MAX - (((uint64_t)w.last + 1) * 0x100000 - 1))
            return false;
        for (size_t i = 0; i < info->window_count; i++) {
            const struct acpi_ecam *prev = &info->windows[i];
            if (prev->segment == w.segment && prev->first <= w.last && w.first <= prev->last)
                return false;
        }
        info->windows[info->window_count++] = w;
    }
    return true;
}

// Call with fresh scratch state. Discard it on any failure.
bool acpi_parse(struct acpi_info *info, struct acpi_table t)
{
    if (!valid(t))
        return false;
    const uint8_t *p = t.data;
    if (!memcmp(p, "APIC", 4))
        return parse_madt(&info->madt, t);
    if (!memcmp(p, "FACP", 4))
        return parse_fadt(&info->fadt, t);
    if (!memcmp(p, "MCFG", 4))
        return parse_mcfg(info, t);
    if (!memcmp(p, "HPET", 4)) {
        // IA-PC HPET 1.0a §3.2.4. Keep the first block for the clock source.
        if (t.length < 56 || p[40] != 0 || !u64(p + 44))
            return false;
        if (!info->hpet.base.address)
            info->hpet =
                (struct acpi_hpet){u32(p + 36), gas(p + 40), p[52], p[55] & 15, u16(p + 53)};
    }
    return true;
}

// RSDP, RSDT and XSDT (ACPI 6.5-A §§5.2.5–5.2.8). Read the short prefix
// first, then map the advertised length and recheck the complete object.
static uint64_t root_address(const struct acpi_source *s, phys_addr pa, uint8_t *revision)
{
    const uint8_t *p = s->map(pa, 20);
    if (!p)
        return 0;
    bool ok = !memcmp(p, "RSD PTR ", 8) && checksum(p, 20);
    *revision = p[15];
    uint64_t root = u32(p + 16);
    s->unmap(p, 20);
    if (!ok || *revision < 2)
        return ok ? root : 0;
    p = s->map(pa, 36);
    if (!p)
        return 0;
    uint32_t len = u32(p + 20);
    s->unmap(p, 36);
    if (len < 36 || len > PAGE_SIZE)
        return 0;
    p = s->map(pa, len);
    if (!p)
        return 0;
    ok = !memcmp(p, "RSD PTR ", 8) && p[15] == *revision && u32(p + 20) == len && checksum(p, 20) &&
         checksum(p, len);
    root = u64(p + 24);
    s->unmap(p, len);
    return ok ? root : 0;
}

static struct acpi_table load_table(const struct acpi_source *s, phys_addr pa)
{
    if (!pa.value)
        return (struct acpi_table){0};
    const uint8_t *p = s->map(pa, SDT_HEADER);
    if (!p)
        return (struct acpi_table){0};
    uint32_t len = u32(p + 4);
    s->unmap(p, SDT_HEADER);
    if (len < SDT_HEADER || len > SDT_LIMIT)
        return (struct acpi_table){0};
    return (struct acpi_table){s->map(pa, len), len};
}

bool acpi_discover(struct acpi_info *info, const struct acpi_source *s, phys_addr rsdp)
{
    memset(info, 0, sizeof(*info));
    phys_addr address = {root_address(s, rsdp, &info->revision)};
    struct acpi_table root = load_table(s, address);
    bool extended = info->revision >= 2;
    size_t step = extended ? 8 : 4;
    if (!valid(root) || memcmp(root.data, extended ? "XSDT" : "RSDT", 4) ||
        (root.length - SDT_HEADER) % step ||
        (root.length - SDT_HEADER) / step > COUNT(info->tables))
        goto fail;
    for (size_t i = SDT_HEADER; i < root.length; i += step) {
        const uint8_t *entry = root.data + i;
        phys_addr pa = {extended ? u64(entry) : u32(entry)};
        struct acpi_table t = load_table(s, pa);
        if (!t.data)
            goto fail;
        info->tables[info->count++] = t;
        if (!acpi_parse(info, t))
            goto fail;
    }
    if (!acpi_find(info, "APIC", 0) || acpi_find(info, "APIC", 1) || !acpi_find(info, "FACP", 0) ||
        acpi_find(info, "FACP", 1))
        goto fail;
    s->unmap(root.data, root.length);
    return true;
fail:
    if (root.data)
        s->unmap(root.data, root.length);
    for (size_t i = 0; i < info->count; ++i)
        s->unmap(info->tables[i].data, info->tables[i].length);
    memset(info, 0, sizeof(*info));
    return false;
}
