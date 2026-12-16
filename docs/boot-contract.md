# Limine to ChitOS

[Limine 12.11.3 bootstrap](https://github.com/Limine-Bootloader/Limine/blob/v12.11.3/bootstrap) pins [protocol commit 877c2d4](https://github.com/Limine-Bootloader/limine-protocol/blob/877c2d4c50e170575f8b8e7fbf7b8fa89b1dc157/PROTOCOL.md). The section names below refer to that revision. Use its header for constants.

## Loader responsibilities

- **General Notes, Requests Delimiters, Base Revisions.** System V AMD64 ABI without floating point or SIMD. Eight-byte aligned request records sit between start and end markers. Check that Limine cleared word 2 and wrote revision 6 into word 1, counting from zero.
- **Machine State at Entry, x86-64.** RIP is the ELF entry. Long mode, paging, PAE and write protection are active. NX is enabled when supported. CS is 0x28, the data selectors are 0x30 and FS/GS bases are zero. RFLAGS is 2, so IF and DF are clear. There is no usable IDT or TSS. UEFI boot services have exited.
- **Stack Size.** The initial stack is at least 64 KiB with a zero return address. RSP points at that return slot. Other general registers start at zero. The kernel must never return to the loader.
- **Memory Layout at Entry, Paging Mode.** ChitOS requests four levels only. Use ELF virtual addresses for the image and the executable address response for its physical base. There is no identity-map guarantee. Discover the higher-half direct map (HHDM) offset. It covers usable, loader-reclaimable, executable/module, framebuffer, reserved-mapped, ACPI reclaimable and ACPI NVS regions. Never assume it covers arbitrary MMIO.
- **Memory Map and RSDP.** The RSDP address is virtual at revision 6. Keep all loader-reclaimable pages reserved while any responses, stack, GDT, AP startup records or loader page tables are live. M4 copies data. Reclamation must wait for replacement of all live objects, including the M5 page tables and later AP dependencies.

## Observable result

Validate response pointers before access. Report firmware, loader name and version, build identity, map count, HHDM offset and framebuffer dimensions. Use COM1 for the marker and debugcon for failures before serial is available. A normal entry halts with interrupts disabled. The harness owns shutdown after success. A deliberately broken build must fail without ever printing the marker.

## Device and test references

- [Limine CONFIG](https://github.com/Limine-Bootloader/Limine/blob/v12.11.3/CONFIG.md) defines timeout, Limine entries and boot paths. [USAGE](https://github.com/Limine-Bootloader/Limine/blob/v12.11.3/USAGE.md) specifies both El Torito images and BIOS installation.
- The UART follows the [PC16550D data sheet](https://www.ti.com/lit/ds/symlink/pc16550d.pdf), register set, divisor latch, FIFO control, line control and line status descriptions. COM1 uses the QEMU PC base 0x3f8. The line-status poll is bounded before clocks exist.
- [QEMU invocation](https://www.qemu.org/docs/master/system/invocation.html) covers serial, debugcon, monitor, pflash and paused startup. [GDB usage](https://www.qemu.org/docs/master/system/gdb.html) covers remote hardware breakpoints. The harness checks the HMP register dump for HLT and the post-HLT RIP. A silent halt has a different result from a guest that never reaches the halt instruction.
