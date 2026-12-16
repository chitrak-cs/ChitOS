# ChitOS roadmap

**M0–M3 passed on 16 December 2026.** M4 is next, covering physical memory ownership and allocation. The owner approved the 0.1 goal of booting on four CPUs under both firmware modes, loading a driver at runtime, mounting FAT32, running a shell and user programs, and shutting down cleanly.

The table below summarizes scope. See [contributor instructions](CONTRIBUTING.md) for reproduction steps.

| # | Milestone | Done when (short form) |
| --- | --- | --- |
| M0 | Design review and environment | Decisions recorded, tools installed and versioned, owner authorizes M1 |
| M1 | First boot | Kernel's own serial message seen in UEFI and BIOS; harness detects pass and fail |
| M2 | Diagnostics library | printf, logging, panic with symbolised backtrace, framebuffer console, ktest skeleton |
| M3 | CPU tables and fault reporting | Own GDT/TSS/IDT; every controlled fault reports cause and location |
| M4 | Physical memory | Frame allocator excludes reserved memory; exhaustion and reuse behave |
| M5 | Virtual memory | Own page tables with per-section permissions, NX, guard pages |
| M6 | Kernel heap | Slab kmalloc/kfree plus vmalloc, stress-tested |
| M7 | ACPI tables | MADT, FADT, HPET and MCFG parsed defensively |
| M8 | Interrupt controllers | PIC masked; LAPIC and IOAPIC routing; IRQ API |
| M9 | Timekeeping | HPET/TSC clocksource, LAPIC timer ticks, RTC wall clock |
| M10 | First devices | Interrupt-driven serial input and PS/2 keyboard; kernel debug shell |
| M11 | Threads and scheduler | Preemptive kernel threads, locks, sleep, wait queues |
| M12 | SMP | All CPUs scheduling; IPIs; TLB shootdown |
| M13 | Driver model and built-in modules | Initcalls, bus/device/driver model, ops-table interfaces |
| M14 | Loadable kernel modules | ELF `.ko` load, relocate, link, unload, without leaks |
| M15 | PCI/PCIe | ECAM enumeration, BARs, MSI/MSI-X |
| M16 | VFS and initrd | VFS core, tmpfs, devfs, tar initrd as the root |
| M17 | Block storage | Block layer, virtio-blk, GPT, FAT32 read/write |
| M18 | User mode and processes | Ring 3, syscalls, ELF loader, fork/exec/wait, fault isolation |
| M19 | Userland | libc, init, shell, TTY, pipes, signals, coreutils |
| M20 | Power management | Clean poweroff and reboot through ACPI |
| M21 | Release 0.1 | CI, hardening, documentation, tagged release |
| M22 | Optional tracks | Owner picks: GUI, networking, ext2/NVMe, security, USB, real hardware |

## M0 evidence · 16 December 2026

- **Inputs** — Initial Ubuntu environment, [Limine pin](third_party/limine.version).
- **Run** — `tools/setup-ubuntu && tools/fetch-limine && tools/check-env` in the project root. Expected matching LLVM 18 tools, both firmware families, storage utilities and verified loader inputs.
- **Observed** — Seven Ubuntu packages verified and unpacked locally. All tools resolved under the project environment. Loader and header hashes passed, the host program reported Limine 12.11.3, and OVMF and SeaBIOS images were present. A DNS timeout during download was resolved using the identical verified release asset from the GitHub API.
- **Decisions** — [R1–R8 and D1–D18](ARCHITECTURE.md) reviewed. Owner approved M1, Ubuntu LLVM 18, AT&T assembly, milestone notes, the release goal and Limine with its header. The licence was deferred during M0. The owner subsequently selected MIT before the first commit.
- **Limits** — Setup did not test a kernel. No system-wide installation, real hardware, repository commit or publication. See [M0 notes](docs/notes/M0.md).

## M1 evidence · 16 December 2026

**Source** — `source-db011ca07040`. With no commit yet, the build ID comes from the build inputs. The working tree ISO has SHA-256 `9097342059358fd40907aaf123da300360d8a1dc66e897d22af58b113dc2091c`. The unstripped ELF has SHA-256 `7f604a9c16b0a21f5d6d071274bdcdc7885a592ca17986ce1f9a3627167ee7f5`.

**Reproduction** — Use [the build instructions](CONTRIBUTING.md). The main run used `make -j4 test compdb build/debug/chitos.iso`. The independent checkout used a temporary Git index and `git checkout-index` to export only source files. It reused verified package archives, installed the tools locally, then ran `make clean`, `make -j4 all iso compdb` and `make test`. No compiled outputs were shared. The fresh ISO hash was `bb230f96abeaf7d96f2ad0ee21d3f967798d2b74aa96956ab5050e44b2ead22a`. The images are not byte-identical. Debug paths and ISO metadata vary between builds.

| Check | Expected | Observed in clean checkout |
| --- | --- | --- |
| UEFI, max | Two independent matching banners and halted kernels within 20 s each | Passed in 2.23 and 2.24 s |
| BIOS, max | Same | Passed in 0.37 and 0.36 s |
| UEFI, qemu64 | Same | Passed in 2.86 and 2.76 s |
| BIOS, qemu64 | Same | Passed in 0.37 and 0.36 s |
| Failure control | Halt at kernel label with no marker, classified FAIL | Detected in 0.36 s. Direct `tools/run-qemu broken` also returned 1 in the working tree |
| Hardware breakpoint | Stop at the ELF entry with source | GDB stopped at `kmain`, `kernel/core/main.c:46`, address `0xffffffff80000000` |
| ELF and runtime | Three 4 KiB-aligned loads, no unresolved symbols or recursive memory helpers | RX, R, RW in order. Request bounds, disassembly and formatting passed |

**Logs** — In `build/test-logs/` the main runs were `20261216T050349Z-8ib5a5a4` and `20261216T050403Z-00b6ucec`. Clean checkout runs were `20261216T050400Z-shbg5x91` and `20261216T050414Z-aloyszwk` under `build/checkout.9KepJjKI/build/test-logs/`. The separate low-optimization debug session also stopped at the correct source line. Both system OVMF files retained their original hashes.

**Scope** — One emulated CPU, 512 MiB, TCG, q35. The banner goes to serial. The kernel reports framebuffer dimensions but has no graphical console, keyboard handling or shell. No physical device testing. See [M1 notes](docs/notes/M1.md).

## M2 evidence · 16 December 2026

The [diagnostics implementation](docs/notes/M2.md) passed `make -j4 test compdb` at commit `d51c2ca`. SHA-256 of the tested ISO was `c40240f9a972ccebcc989ce685722e2e5795d7298863f9fd561e488a12eb91b8`.

| Check | Expected and observed |
| --- | --- |
| Host logic | Formatting matched libc for the supported cases. Truncation, integer limits, ring wrap, duplicate sinks, scrolling, alternate channel order and padded pitch passed under ASan and UBSan. |
| Boot regression | Run `20261216T051827Z-_47rxz7i` passed eight fresh boots plus the GDB hardware breakpoint. The first max-CPU guest in each firmware mode passed pixel checks for the title and marker. [UEFI capture](docs/boot.png) |
| In-kernel tests | Run `20261216T051826Z-z0lqgbso` passed the console case and matched intentional panics for `panic_selftest` and `ubsan_selftest`, including named frames, messages and exit codes. |
| Negative control | Run `20261216T051842Z-b147c1g_` correctly reported FAIL for the broken entry in 0.36 seconds. |
| Starter font | Run `20261216T051428Z-aonkwgac` passed the eight boots and GDB with Spleen. Its BIOS display was inspected before switching the default to ChitOS. |

The console is ASCII-only. Panic registers represent the diagnostic routine's live state. Hardware exception frames arrive in M3. Only one emulated CPU was used. No physical devices were tested.

## M3 evidence · 16 December 2026

**Revision and command.** A clean local clone of `c3f6cca` ran the documented setup with cached, checksum-verified downloads, then `make -j6 test compdb`. The clone had no previous kernel outputs. Its ISO SHA-256 was `e148e3edfd0770404c89a26260242483674e7c1d48ec3944d73e6d8a694f6f2e`. See the [UEFI capture](docs/boot-m3.png), [interrupt contract](docs/interrupts.md) and [M3 notes](docs/notes/M3.md). The M1 marker remains the early boot checkpoint. CPU discovery and table installation follow it.

**Kernel tests.** Run `20261216T052836Z-xdrjgd0h` passed 40 of 40 cases. Each row below ran on both max and qemu64 under both OVMF and SeaBIOS. Each exception or breakpoint PC was independently resolved against the corresponding ELF with LLVM, for 24 addresses in all.

| Case | Expected and observed in all four profiles |
| --- | --- |
| Tables | Active GDTR, IDTR, TR and selectors matched. All 256 gates checked. Software entries on IST2 and IST3 switched stacks and returned. |
| Breakpoint | Vector 3, error 0. IRETQ resumed after INT3 with register sentinels and direction flag intact. |
| Invalid opcode | Vector 6, error 0. Saved RIP and frame zero named ud_selftest. |
| Divide error | Vector 0, error 0. Saved RIP and frame zero named de_selftest. |
| Page fault | Vector 14, error 0. CR2 was 0x1000 and the decoded cause was an absent page on a supervisor read in pf_selftest. |
| Noncanonical address | Vector 13, error 0. gp_selftest reported no selector. |
| Invalid selector | Vector 13, error 0x38. selector_selftest reported GDT index 7 with the external bit clear. |
| Prior diagnostics | Console, panic and signed-overflow tests passed with their expected guest exit codes. |

**Regression and controls.** Run `20261216T052939Z-f23x825x` passed eight normal boots and the GDB check. The first max-CPU guest on each firmware passed framebuffer verification. Run `20261216T052953Z-uwasu6j1` correctly classified the deliberately broken entry as FAIL. Host sanitizer tests, formatting, ELF permissions, the runtime and all 256 linked stub encodings passed. In a separate check, seven altered page-fault transcripts were rejected. All seven new cases also passed in a BIOS max debug build. The alternate Spleen font passed UEFI normal and BIOS debug display checks.

**Limits.** Single-CPU TCG guests only. The emergency-stack probes exercised gate transitions, without a physical NMI or machine check. The double-fault gate and stack were inspected. The stack-overflow double-fault test needs M5 guard pages. External interrupt delivery remains disabled until M8.
