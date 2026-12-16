#include "early.h"
#include <limine.h>

// See docs/boot-contract.md and the corresponding features of protocol 877c2d4.
#define RECORD(place) __attribute__((used, aligned(8), section(".requests." place)))
#define REQUEST(type, id_value)                                                                    \
    static volatile struct limine_##type##_request type RECORD("body") = {.id = id_value}

static volatile uint64_t start[] RECORD("start") = LIMINE_REQUESTS_START_MARKER;
static volatile uint64_t base[] RECORD("body") = LIMINE_BASE_REVISION(6);
REQUEST(bootloader_info, LIMINE_BOOTLOADER_INFO_REQUEST_ID);
REQUEST(firmware_type, LIMINE_FIRMWARE_TYPE_REQUEST_ID);
REQUEST(framebuffer, LIMINE_FRAMEBUFFER_REQUEST_ID);
REQUEST(memmap, LIMINE_MEMMAP_REQUEST_ID);
REQUEST(hhdm, LIMINE_HHDM_REQUEST_ID);
REQUEST(executable_address, LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID);
REQUEST(executable_file, LIMINE_EXECUTABLE_FILE_REQUEST_ID);
REQUEST(executable_cmdline, LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID);
REQUEST(rsdp, LIMINE_RSDP_REQUEST_ID);
REQUEST(date_at_boot, LIMINE_DATE_AT_BOOT_REQUEST_ID);
REQUEST(mp, LIMINE_MP_REQUEST_ID);
REQUEST(module, LIMINE_MODULE_REQUEST_ID);
static volatile struct limine_stack_size_request stack RECORD("body") = {
    .id = LIMINE_STACK_SIZE_REQUEST_ID, .stack_size = 65536};
static volatile struct limine_paging_mode_request paging RECORD("body") = {
    .id = LIMINE_PAGING_MODE_REQUEST_ID,
    .revision = 1,
    .mode = LIMINE_PAGING_MODE_X86_64_4LVL,
    .min_mode = LIMINE_PAGING_MODE_X86_64_4LVL,
    .max_mode = LIMINE_PAGING_MODE_X86_64_4LVL};
static volatile uint64_t end[] RECORD("end") = LIMINE_REQUESTS_END_MARKER;

static void number(uint64_t value, unsigned radix)
{
    char buf[21];
    char *p = buf + sizeof(buf);
    *--p = 0;
    do {
        *--p = "0123456789abcdef"[value % radix];
        value /= radix;
    } while (value);
    serial_write(p);
}

_Noreturn void kmain(void)
{
#ifdef CHITOS_BROKEN_ENTRY
    halt();
#endif
    if (!LIMINE_BASE_REVISION_SUPPORTED(base) || LIMINE_LOADED_BASE_REVISION(base) != 6) {
        debug_write("CHITOS-FAIL unsupported Limine revision\n");
        halt();
    }
    serial_init();
    const struct limine_bootloader_info_response *loader = bootloader_info.response;
    const struct limine_framebuffer_response *fb = framebuffer.response;
    const struct limine_firmware_type_response *fw = firmware_type.response;
    if (!loader || !loader->name || !loader->version || !fw || !memmap.response ||
        !memmap.response->entry_count || !hhdm.response || !fb || !fb->framebuffer_count ||
        !fb->framebuffers || !fb->framebuffers[0] || !paging.response ||
        paging.response->mode != LIMINE_PAGING_MODE_X86_64_4LVL || !executable_address.response ||
        !executable_file.response || !executable_cmdline.response || !stack.response) {
        serial_write("CHITOS-FAIL incomplete boot handoff\r\n");
        halt();
    }
    const char *firmware;
    if (fw->firmware_type == LIMINE_FIRMWARE_TYPE_EFI64)
        firmware = "UEFI";
    else if (fw->firmware_type == LIMINE_FIRMWARE_TYPE_X86BIOS)
        firmware = "BIOS";
    else {
        serial_write("CHITOS-FAIL unexpected firmware\r\n");
        halt();
    }

    serial_write("ChitOS M1 build=" CHITOS_BUILD_ID "\r\nfirmware=");
    serial_write(firmware);
    serial_write(" loader=");
    serial_write(loader->name);
    serial_write(" ");
    serial_write(loader->version);
    serial_write("\r\nmemmap=");
    number(memmap.response->entry_count, 10);
    serial_write(" hhdm=0x");
    number(hhdm.response->offset, 16);
    serial_write(" framebuffer=");
    number(fb->framebuffers[0]->width, 10);
    serial_write("x");
    number(fb->framebuffers[0]->height, 10);
    serial_write("\r\nCHITOS-M1-BOOT-OK\r\n");
    halt();
}
