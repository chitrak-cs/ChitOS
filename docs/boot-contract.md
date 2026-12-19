# Limine to ChitOS

[Limine 12.11.3 bootstrap](https://github.com/Limine-Bootloader/Limine/blob/v12.11.3/bootstrap) pins [protocol commit 877c2d4](https://github.com/Limine-Bootloader/limine-protocol/blob/877c2d4c50e170575f8b8e7fbf7b8fa89b1dc157/PROTOCOL.md). The section names below refer to that revision. Use its header for constants.

## Loader responsibilities

- **General Notes, Requests Delimiters, Base Revisions.** System V AMD64 ABI without floating point or SIMD. Eight-byte aligned request records sit between start and end markers. Check that Limine cleared word 2 and wrote revision 6 into word 1, counting from zero.
- **Machine State at Entry, x86-64.** RIP is the ELF entry. Long mode, paging, PAE and write protection are active. NX is enabled when supported. CS is 0x28, the data selectors are 0x30 and FS/GS bases are zero. RFLAGS is 2, so IF and DF are clear. There is no usable IDT or TSS. UEFI boot services have exited.
- **Stack Size.** The initial stack is at least 64 KiB with a zero return address. RSP points at that return slot. Other general registers start at zero. The kernel must never return to the loader.
- **Memory Layout at Entry, Paging Mode.** ChitOS requests four levels only. Use ELF virtual addresses for the image and the executable address response for its physical base. There is no identity-map guarantee. Discover the higher-half direct map (HHDM) offset. It covers usable, loader-reclaimable, executable/module, framebuffer, reserved-mapped, ACPI reclaimable and ACPI NVS regions. Never assume it covers arbitrary MMIO.
- **Memory Map and RSDP.** The RSDP address is virtual at revision 6. Keep all loader-reclaimable pages reserved while any responses, stack, GDT, AP startup records or loader page tables are live. M4 copies data. Reclamation must wait for replacement of all live objects, including the M5 page tables and later AP dependencies.

## Observable result

Validate response pointers before access. Report firmware, loader name and version, build identity, map count, HHDM offset and framebuffer dimensions. Use COM1 for the marker and debugcon for failures before serial is available. After ACPI discovery, the bootstrap CPU configures the [interrupt controllers](interrupts.md#device-interrupts) with all external inputs masked. It enables interrupts and reports `CHITOS-M8-IRQ-OK`. M9 then samples the RTC, calibrates the [clock and timer](notes/M9.md) with IF clear, and enables 1 kHz periodic delivery. The kernel reports UTC and `CHITOS-M9-TIME-OK`. An explicit `ktest=NAME` runs first and terminates the test guest. Otherwise the last exact space-delimited `kshell=on` or `kshell=off` token selects the [debug shell](notes/M10.md). Release defaults to off and debug defaults to on. With the shell enabled, input starts with IF set. The kernel clears the display, writes the shell header, sends `CHITOS-M10-SHELL-OK` on serial and prompts for input. With it disabled, the kernel clears IF for the final diagnostic halt. The harness owns shutdown after success. A deliberately broken build must fail without ever printing the marker.

## Device and test references

- [Limine CONFIG](https://github.com/Limine-Bootloader/Limine/blob/v12.11.3/CONFIG.md) defines timeout, Limine entries and boot paths. [USAGE](https://github.com/Limine-Bootloader/Limine/blob/v12.11.3/USAGE.md) specifies both El Torito images and BIOS installation.
- The UART follows the [PC16550D data sheet](https://www.ti.com/lit/ds/symlink/pc16550d.pdf), register set, divisor latch, FIFO control, line control and line status descriptions. COM1 uses the QEMU PC base 0x3f8. The line-status poll is bounded before clocks exist.
- [QEMU invocation](https://www.qemu.org/docs/master/system/invocation.html) covers serial, debugcon, monitor, pflash and paused startup. [GDB usage](https://www.qemu.org/docs/master/system/gdb.html) covers remote hardware breakpoints. The harness checks the HMP register dump for HLT and the post-HLT RIP. A silent halt has a different result from a guest that never reaches the halt instruction.

## Physical memory ownership at M4

After installing the CPU tables, the bootstrap CPU runs [memory_init](../kernel/core/boot.c) with interrupts disabled. The pinned protocol's **Memory Map Feature** guarantees sorted entries and aligned, exclusive usable and bootloader-reclaimable ranges. ChitOS copies every entry by value into kernel BSS. It rejects a missing, empty, oversized, unsorted, wrapping or contradictory handoff before placing any allocator metadata. Overlap between ordinary reserved entries is legal. Their reported byte totals sum each type's entries and cannot be added together to infer installed RAM.

The kernel keeps the HHDM offset, the executable's physical base, the physical addresses of the active framebuffer and optional RSDP, module locations, lengths, paths and arguments, and CPU identifiers. The console owns a copy of the active mode fields. At M7 the PC boot path requires an RSDP. After switching to the kernel page tables, it explicitly maps the physical RSDP and follows the validated [ACPI table chain](notes/M7.md). The firmware pages remain reserved while the catalog is live. M4 supports up to 1,024 map entries, 256 CPU records and 32 modules with paths and arguments of at most 255 bytes each. Oversized inputs stop boot instead of silently dropping reservations or truncating strings.

The [address helpers](../kernel/mm/bootmem.c) translate individual addresses only within the mapped types listed above. They check the copied map in both directions. A direct-map address gives no permission to allocate or modify the underlying page. Callers must establish coverage of the entire range before using a multi-byte object.

### Boot data retired

This is a future, one-way ownership transition. M4 never releases loader memory. All of these conditions must hold before a future allocator may admit even one bootloader-reclaimable frame.

1. All consumers have copied or finished using response fields and strings, including the boot command line. No saved pointer can lead back to a response. The kernel has kept its own framebuffer description, RSDP location, module records and CPU topology.
2. Every active CPU has switched to kernel-owned stacks, descriptor tables and page tables. M5 replaces the bootstrap stack, IST pointers and CR3, and copies the command line into a 1,024-byte kernel buffer including the terminator. See the [virtual memory layout](memory-layout.md).
3. Every secondary CPU has finished using the Limine trampoline, startup stack and MP mailbox. Copying the CPU IDs cannot replace the live mailbox needed to start an AP in M12.
4. After synchronizing the CPUs and dropping all remaining loader references, the kernel can explicitly admit eligible loader pages exactly once, preserving the low 1 MiB reservation. ACPI memory, module payloads, the kernel, framebuffer and allocator metadata retain separate lifetimes.
