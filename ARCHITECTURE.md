# ChitOS architecture

## Requirements accepted on 16 December 2026

These decisions define the initial release and the platform used to verify it.

| ID | Decision and consequence | Applies from |
| --- | --- | --- |
| R1 | Target x86-64 long mode only. Keep machine code in `kernel/arch/x86_64/`. | M1 |
| R2 | Use C and minimal assembly for CPU operations and transitions. | M1 |
| R3 | Use Clang and LLVM for consistent kernel and user builds. | M1 |
| R4 | Use Limine and its native protocol to enter a 64-bit kernel. | M1 |
| R5 | Use a modular monolithic kernel. Keep one privileged address space with explicit subsystem interfaces. | M1, M13–14 |
| R6 | Run routine tests in disposable QEMU guests to isolate host state. | M1 |
| R7 | Keep debug symbols and use GDB over a private QEMU socket for source-level diagnosis. | M1 |
| R8 | Owner selected GPT-6.3 Astra. Apply the same evidence requirements to AI contributions. | M0 |

## Decision record · 16 December 2026

All entries are accepted unless explicitly flagged. Later milestones still require their own evidence.

| ID | Choice and rationale | Consequence |
| --- | --- | --- |
| D1 | UEFI first, BIOS second to expose firmware assumptions | M1 tests one hybrid ISO under OVMF and SeaBIOS |
| D2 | Pin [Limine 12.11.3](https://github.com/Limine-Bootloader/Limine/releases/tag/v12.11.3) and its matching protocol to prevent drift | M0 verifies [checksums](third_party/limine.version) before building the host tool |
| D3 | Base revision 6, highest in the [pinned specification](https://github.com/Limine-Bootloader/limine-protocol/blob/877c2d4c50e170575f8b8e7fbf7b8fa89b1dc157/PROTOCOL.md) | M1 checks the negotiated revision before reading responses |
| D4 | Ubuntu LLVM 18 matches installed Clang | M0 uses LLD and matching LLVM inspection tools |
| D5 | Owner chose Clang integrated assembler and AT&T syntax | M1 onward uses inline instructions or preprocessed .S sources |
| D6 | GNU C17 for Clang 18 support | M1 builds explicitly select the dialect |
| D7 | Freestanding kernel model, static non-PIE, no red zone, FP/SIMD or stack protector, full symbols and frame pointers | M1 uses O2 normally and a low-optimization debug build. Revisit protection in M21 |
| D8 | Static ELF64 at `0xffffffff80000000` with separate RX, R and RW loads | M1 aligns to 4 KiB and retains requests in RW memory. M5 reuses the boundaries |
| D9 | GNU Make, dependency files and compilation database for incremental builds | M1 keeps outputs in `build/` |
| D10 | xorriso and Limine BIOS installation for a shared image | M1 uses optical media. GPT storage waits for M17 |
| D11 | Polled COM1 at 115200 8N1 for early observable output | M1 tests serial. Debugcon covers UART failure. M2 mirrors output to the framebuffer |
| D12 | QEMU debug exit for deterministic test completion | M1 normal boot halts after the marker. The failure fixture halts silently and the monitor verifies its instruction pointer. M2 adds ktest exit codes |
| D13 | Owner approved Limine (BSD-2-Clause) and the protocol header (0BSD) | M1 includes upstream notices. M2 uses original ChitOS glyphs by default. Spleen 2.3.0 (BSD-2-Clause) is the approved fallback. uACPI and mlibc remain unapproved |
| D14 | Owner selected [MIT](LICENSE) on 16 December 2026 | Covers original code, artwork and documentation. Upstream components retain their own terms |
| D15 | Four-level paging simplifies the address space | M1 fixes minimum and maximum to four levels. M5 owns the tables |
| D16 | ChitOS syscall numbers and System V-style register conventions | M18 uses RAX for number and RDI, RSI, RDX, R10, R8, R9 for arguments. Validate user return state before return |
| D17 | q35, TCG, 512 MiB, max and qemu64 for CPU coverage | M1 starts with one CPU. M12 adds four CPUs |
| D18 | Keep page zero unmapped, discover the direct map, reserve distinct virtual windows | M5 checks overlap and fixes the [window boundaries](docs/memory-layout.md). M14 modules stay within the top 2 GiB |

## First boot contract

Limine loads the ELF on either firmware, maps the three segments and transfers to the C entry with interrupts disabled. ChitOS verifies the handoff, initializes COM1, reports the build and guest state, then emits `CHITOS-M1-BOOT-OK` before initializing its CPU tables and memory managers. The harness checks firmware, banner and marker in order within a deadline. See the [handoff details](docs/boot-contract.md).

## CPU exception handling · 16 December 2026

M3 replaces the loader's GDT with bootstrap-CPU code, data and TSS descriptors, loads the task register and installs 256 interrupt gates. The kernel uses one shared frame layout for returning traps and fatal exceptions. Separate 16 KiB stacks protect double fault, NMI and machine check from a damaged regular stack. Maskable interrupts remain disabled until the controller and acknowledgement paths exist. See the [vector map, frame offsets and sources](docs/interrupts.md).

## Physical memory · 16 December 2026

M4 uses a [compact bitmap](kernel/mm/pmm.c) over 4 KiB frames in Limine usable ranges above the first MiB. The bitmap occupies whole pages at the start of the first sufficiently large usable span. Physical holes consume no bits. Only the bootstrap CPU may use the pool, with interrupts disabled. There is no allocator lock yet. Revisit synchronization before concurrent allocation.

The [frame API](kernel/include/pmm.h) takes byte alignments and frame counts, returns 0 or a negative errno, and writes the physical result only on success. An allocation owns exactly the returned run until a matching free. The [boot contract](docs/boot-contract.md#boot-data-retired) specifies when loader pages can change ownership. A buddy allocator behind the same API is planned by M15. See the [M4 notes](docs/notes/M4.md) for the bitmap and tests.

## Virtual memory · 17 December 2026

The bootstrap CPU builds and activates a kernel-owned four-level address space. The [memory layout](docs/memory-layout.md) specifies kernel permissions, the direct map, guarded stacks, device mappings and local invalidation. The kernel requires NX, PAT and PGE. Hardware interrupts remain disabled. A successful switch emits `CHITOS-M5-VM-OK` after CPU and stack checks. See the [M5 notes](docs/notes/M5.md).

## Kernel heap · 17 December 2026

M6 adds eight slab classes, named object caches and separately tracked page runs. Small allocations share frames. Large kmalloc buffers require contiguous frames. Virtual buffers use individually mapped frames. The bootstrap CPU owns all metadata with interrupts disabled, and no path sleeps. Revisit synchronization, interrupt context and reclaim before enabling concurrent allocation. The [heap notes](docs/notes/M6.md) cover ownership, release, debug instrumentation and current limits.

## ACPI discovery · 17 December 2026

M7 separates the [table parser](kernel/acpi/parse.c) from [firmware mapping](kernel/acpi/init.c). The bootstrap CPU owns discovery after the VM and heap are online, with interrupts disabled. It retains verified child tables in read-only, non-executable mappings and exposes a [read-only catalog](kernel/include/acpi.h). The current PC profile requires an RSDP, one MADT and one FADT. An invalid root, inaccessible child or malformed known record stops boot after cleanup. The [ACPI notes](docs/notes/M7.md) describe lookup, limits and lifetimes. The controller and clock drivers will own register access. Discovery reads only table data.

## Interrupt controllers · 19 December 2026

M8 gives the bootstrap CPU exclusive ownership of the PICs, local APIC and I/O APIC register windows. It masks legacy delivery, installs fixed routes from the MADT and verifies all device inputs are masked before enabling interrupts. The [IRQ API](kernel/include/irq.h) grants exclusive ownership of a line. Drivers acknowledge their devices and the dispatcher owns EOI. The [interrupt contract](docs/interrupts.md#device-interrupts) defines the vector map, register ordering, context rules and release conditions. Local interrupt exclusion protects controller access and the logging lock on one active CPU. M12 must add cross-CPU synchronization before secondary CPUs share this state.

## Timekeeping · 19 December 2026

M9 uses an independent counter for elapsed time and a periodic local APIC interrupt for deadlines. The bootstrap CPU reads HPET when present, otherwise PIT channel 2. An invariant TSC with a valid calibration takes over while preserving elapsed nanoseconds. The RTC supplies a UTC boot sample. The [time API](kernel/include/ktime.h) uses absolute monotonic nanoseconds for deadlines. Caller-owned callbacks run on the bootstrap CPU in interrupt context with IF clear. Local interrupt exclusion serializes sampling and queue edits. Before using additional CPUs, define a shared time base, per-CPU event ownership and synchronization. See the [timekeeping notes](docs/notes/M9.md) for the calibration, wrap intervals and callback lifetime.

## Console input and kernel shell · 19 December 2026

M10 adds an opt-in [kernel shell](kernel/core/kshell.c) after the test selector. Release images require `kshell=on`. Debug images default to interactive use. The [x86 input drivers](kernel/arch/x86_64/input.c) claim COM1 receive and, after a bounded probe, the first PS/2 port. Transmit stays polled so early and panic output can run with interrupts disabled. A missing keyboard leaves the serial shell available.

Both IRQ handlers write into one fixed [event queue](kernel/input/queue.c). The foreground shell is its sole consumer. Local interrupt exclusion serializes access on the bootstrap CPU. The queue preserves handler delivery order, signals input loss and never allocates. The shell discards a damaged line before accepting a new command. The [input notes](docs/notes/M10.md) explain wakeup ordering, device ownership and the tests. Thread scheduling will require a blocking reader and coordinated wakeups. Sharing this queue across CPUs will require synchronization beyond local interrupt exclusion.
