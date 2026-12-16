#include "boot.h"
#include "console.h"
#include "cpu.h"
#include "diag.h"
#include "early.h"
#include "interrupt.h"
#include "log.h"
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

extern const uint8_t font_start[], font_end[];
_Noreturn void kmain(void);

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

    struct limine_framebuffer *display = fb->framebuffers[0];
    log_message(DEBUG, "entry", "Limine handoff accepted");
    log_register(serial_write);
    if (!console_init(display, font_start, (uintptr_t)font_end - (uintptr_t)font_start)) {
        serial_write("CHITOS-FAIL framebuffer or font unavailable\r\n");
        halt();
    }
    log_register(console_write);
    panic_init((uintptr_t)__builtin_frame_address(0) + 16);
    console_color(0x5de4be);
    kprintf("ChitOS    /    KERNEL DIAGNOSTICS\r\n\r\n");
    console_color(0xe4edfc);
    kprintf("ChitOS M1 build=%s\r\nfirmware=%s loader=%s %s\r\n"
            "memmap=%lu hhdm=0x%lx framebuffer=%lux%lu\r\n",
            CHITOS_BUILD_ID, firmware, loader->name, loader->version, memmap.response->entry_count,
            hhdm.response->offset, display->width, display->height);
    console_color(0x5de4be);
    kprintf("CHITOS-M1-BOOT-OK\r\n\r\n");
    console_color(0x9cb8dd);
    log_message(INFO, "cpu", "x86-64 / 4-level paging");
    cpu_detect();
    interrupt_init();
    memory_init(memmap.response, (virt_addr){hhdm.response->offset}, executable_address.response,
                display, rsdp.response, mp.response, module.response);
    log_message(INFO, "console", "COM1 + framebuffer / %u bpp", (unsigned)display->bpp);
    log_message(INFO, "font", "%s / 8x16", CHITOS_FONT);
    log_message(INFO, "kernel", "Diagnostics ready");
    console_color(0x5de4be);
    ktest_select(executable_cmdline.response->cmdline);
    kprintf("\r\nSystem halted.  No input expected.\r\n");
    halt();
}
