# ChitOS roadmap

**M0–M10 have passed.** M11 is next, covering kernel threads and preemptive scheduling. The owner approved the 0.1 goal of booting on four CPUs under both firmware modes, loading a driver at runtime, mounting FAT32, running a shell and user programs, and shutting down cleanly.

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

## M4 evidence · 16 December 2026

**Revision and command.** A clean local clone of `eb8a72c` installed tools from checksum-verified cached archives and ran `make -j6 test compdb` in 100.57 seconds. ISO SHA-256 was `5686df839c4734fb2280fcb69534731958a193fb5e44815b6620d5fcdba4f930`. See the [boot capture](docs/boot-m4.png), [ownership contract](docs/boot-contract.md#physical-memory-ownership-at-m4), [M4 notes](docs/notes/M4.md) and [reproduction steps](CONTRIBUTING.md#physical-memory-checks). The M1 banner and marker remain early checkpoints. The memory and frames lines show M4 initialization.

**Exhaustion.** Run `20261216T053821Z-2nr12co7` passed 52/52 kernel cases in q35 TCG guests with one CPU and 512 MiB. Each single-frame allocation matched the next eligible page of the copied map. The allocator excluded low memory, the eight bitmap pages and every non-usable range. Each guest returned −12 at exhaustion, restored its full capacity and successfully allocated again.

| Firmware | CPU | Frames allocated | Frames restored |
| --- | --- | ---: | ---: |
| SeaBIOS | max | 130,559 | 130,559 |
| SeaBIOS | qemu64 | 130,556 | 130,556 |
| OVMF | max | 120,111 | 120,111 |
| OVMF | qemu64 | 119,086 | 119,086 |

**Other guest checks.** All four profiles reused a 2 MiB-aligned run of seven frames and verified every zeroed byte. Debug builds caught a second free at the repeated address with a trace through `free_frames`. The prior diagnostics and exception cases passed, including 24 independent ELF source lookups. Run `20261216T053944Z-e68q9y8u` passed eight normal boots, two framebuffer checks and the GDB breakpoint. Run `20261216T053959Z-5mos_n2d` detected the silent broken entry as intended.

**Host checks.** ASan and UBSan passed map validation, HHDM checks, sparse ranges, invalid frees and 20,000 allocation-model operations with seed `0xc41704`, along with the previous formatter and console tests. Formatting, ELF layout, runtime and 256 linked stubs passed. Eight deliberate transcript changes across each of four exhaustion logs were all rejected, covering missing or misnumbered entries, changed totals, bitmap placement and size, loader ownership and both frame counts.

**Additional coverage.** Run `m4-extra-7b7wjw8j` passed 34/34 supplementary cases. BIOS max exhausted and restored 15,878 frames at 64 MiB and 1,310,134 at 5 GiB. Both sizes passed aligned reuse. Four-vCPU guests passed four normal boots and two allocator cases on the bootstrap CPU. Two UBSan allocator cases, two boots with a test module containing the project licence, and 20 consecutive BIOS max exhaustion runs also passed. The system OVMF images retained their checksums.

**Limits.** The allocator remains single-CPU. The APs stayed parked during four-vCPU tests. Loader pages remain reserved until all live boot dependencies retire. Buddy allocation is due by M15. No physical hardware was tested.

## M5 evidence · 17 December 2026

**Source and scope.** The clean local clone of `a42c0f0` ran `make -j6 test compdb`. Its ISO SHA-256 was `1b827ac2de1a36829114921487f35764224d347999eb28a4061f2a04d03b6490`. The previous session stopped before the last profile finished. The figures below use the complete rerun. See the [memory layout](docs/memory-layout.md), [learning note](docs/notes/M5.md), [UEFI capture](docs/boot-m5.png) and [test guide](CONTRIBUTING.md#virtual-memory-checks).

**Kernel cases.** Run `20261217T124234Z-j7j_8_4u` passed all 76 cases across SeaBIOS and OVMF with the max and qemu64 CPU models under q35 TCG. Each guest switched CR3 and printed `CHITOS-M5-VM-OK`. The following six cases ran in all four profiles.

| Case | Observed result |
| --- | --- |
| Layout | Image translations and permissions, read-only aliases, WC framebuffer, large pages and all four guarded stacks matched |
| Mapping operations | Remap, protection, invalidation, 2 MiB leaves, user mappings and unaligned UC MMIO passed. The free frame count returned to baseline |
| Text write | #PF error 3 at 0xffffffff80000000 |
| Fetch from data | #PF error 17 with CR2 and RIP at nx_target in the matching ELF |
| Guard read | #PF error 0 at 0xffffc00000000000 |
| Stack overflow | QEMU traced nested page faults and vector 8. The double-fault frame landed on IST1 at 0xffffc00000015f50 |

**Independent checks.** Run `m5-monitor-vu1u2_7t` read control registers and walked the live guest tables through QEMU on BIOS and UEFI. Both confirmed the null page, kernel sections, direct aliases, guards, framebuffer cache bits and a 2 MiB leaf. All 42 additional cases passed in `m5-extra-szm_k10b`, including 64 MiB, 5 GiB, four-vCPU startup, debug builds, module boots and 20 repeated layout tests. Three guests with NX, PAT or PGE individually disabled stopped before switching in `m5-features-i7am3138`.

**Limits.** The bootstrap CPU alone used the allocator. The secondary CPUs remained parked. Loader memory stays reserved. The MMIO test checked mappings without accessing device registers. Physical hardware, user-mode execution and remote TLB shootdowns remain untested.

**Regression checks.** Run `20261217T124441Z-t090b2vd` passed eight normal boots, two framebuffer comparisons and GDB. Run `20261217T124456Z-ysp7ruqu` correctly detected the broken image. The full command finished in 143.05 seconds. Host sanitizers, formatting, ELF and vector checks all passed.

## M6 evidence · 17 December 2026

**Build.** A clean local clone of `4307c7e` used checksum-verified cached packages and Limine, then ran `make -j6 test compdb`. The ISO SHA-256 was `75de4b4b4340a0a45604ab0b9e773dc1be5f459d60a04992339b6190ce0bd035`. See the [UEFI capture](docs/boot-m6.png), [heap notes](docs/notes/M6.md) and [reproduction steps](CONTRIBUTING.md#heap-checks).

**Heap stress.** Run `20261217T124911Z-3rq7rks_` used seed `0xc41706` for 100,000 random allocation or release operations per guest, with requests from 1 byte through 64 KiB. After draining live slots, each profile had verified all 50,028 allocations, including 6,294 virtual buffers. Each returned to its post-VM free-frame baseline.

| Firmware | CPU | Free frames before | Free frames after |
| --- | --- | ---: | ---: |
| SeaBIOS | max | 130,488 | 130,488 |
| SeaBIOS | qemu64 | 130,485 | 130,485 |
| OVMF | max | 120,017 | 120,017 |
| OVMF | qemu64 | 118,990 | 118,990 |

**Ownership and error paths.** Named caches reused slots. A 64 KiB kmalloc run was physically contiguous. A virtual buffer spanned deliberately separated frames. With two frames left, vmalloc failed partway through and returned its descriptor, mapped page and reservation. The debug guests reported the exact km32 double-free and red-zone panics. Mock-page sanitizer tests checked both normal and debug slab layouts, including exhaustion, prefix and suffix damage, poison and counters.

**Extra tests.** All 38 cases in `m6-extra-lr60186i` passed. These included 64 MiB and 5 GiB configurations, four-vCPU guests with secondary CPUs parked, three UBSan runs, two module boots and 20 consecutive BIOS max stress runs. The alternative Spleen font passed UEFI normal and BIOS debug display checks in `m6-spleen-i00ozk_q`. The harness rejected 28 modified transcripts or exit codes in `m6-mutant-sl_ev0jq`.

**Limits.** Tests ran under QEMU TCG and on the host against mock pages. The heap is boot-CPU-only with interrupts disabled. Both allocation modes are nonblocking until scheduling and reclaim exist. Thread, inode and file caches used representative test sizes pending their actual type definitions.

**Full regression.** The 92 kernel cases passed on all four firmware and CPU pairings, 23 cases per pairing. Run `20261217T125141Z-85a1dcnk` passed eight normal boots, framebuffer comparisons and the GDB breakpoint. Run `20261217T125156Z-n35itxwu` detected the intentionally broken entry. The full command took 168.27 seconds. Formatting, ELF layout, all 256 vector stubs, host ASan and UBSan checks passed. A separate sanitizer run filled and drained four mock pages at each named object size from 1 to 2,048 bytes in both layouts.

## M7 evidence · 17 December 2026

**Build.** A clean clone of `929eda0` used checksum-verified cached packages and Limine. The ISO SHA-256 was `62423a3d4dded84921dfc626914f267ac0bf1d282e71734de6ce499001d83c57`. See the [UEFI capture](docs/boot-m7.png), [ACPI notes](docs/notes/M7.md) and [reproduction steps](CONTRIBUTING.md#acpi-checks).

**Discovery.** In run `20261217T131309Z-xpwh2_xe`, the one-CPU q35 guests reported the following data. Both firmware profiles described a local APIC at `0xfee00000`, one I/O APIC at `0xfec00000` with GSI base 0 and an ISA IRQ0 override to GSI 2.

| Firmware | RSDP revision | Root | Child tables | HPET | PCI segment 0, buses 0–255 |
| --- | --- | --- | --- | --- | --- |
| SeaBIOS | 0 | RSDT | 5 | `0xfed00000` | `0xb0000000` |
| OVMF | 2 | XSDT | 6 | `0xfed00000` | `0xe0000000` |

Both reported SCI 9, century index `0x32`, a 24-bit PM timer at `0x608` and reset register `0xcf9`. The topology test compared enabled APIC IDs with Limine and inspected each explicit table mapping for read-only, supervisor-only, non-executable access.

**Fault injection.** The guest rejected a bad checksum and a zero-length MADT record with a repaired checksum, then parsed the untouched firmware table and restored its free-frame count. Host tests covered above-4-GiB addresses, indexed SSDTs, disabled processors, x2APICs, NMIs, malformed tables, record capacity and rollback after each simulated mapping failure. A separate ASan and UBSan sweep exercised 529,832 parser calls with buffers of 0–300 bytes, eight start offsets and varied record lengths.

**Extra tests.** Run `m7-extra-uxq0hhcs` passed 34 cases covering 64 MiB and 5 GiB BIOS guests, two and eight CPUs, four debug UBSan boots and 20 consecutive four-CPU corruption tests. Run `m7-spleen-4yldc6pg` passed both alternative font checks. The harness rejected all 28 altered logs in `m7-mutations-f88gqrhj`.

**Limits.** Tests used QEMU TCG and synthetic firmware data. Secondary CPUs remained parked. Discovery read table contents only. Controller programming, external interrupt delivery, timer operation, PCI access and AML execution remain outside M7.

**Full regression.** `make -j6 test compdb` finished in 189.84 seconds. Run `20261217T131309Z-xpwh2_xe` passed 104/104 kernel checks. Each SeaBIOS and OVMF pairing with max and qemu64 passed 25 one-CPU cases and a four-CPU topology case with APIC IDs 0–3. Run `20261217T131602Z-mvbdy913` passed eight normal boots, framebuffer comparisons and the GDB breakpoint. Run `20261217T131616Z-2e4cb9cc` correctly detected the deliberately broken entry. Formatting, ELF layout, all 256 vector stubs and the sanitizer-backed host tests passed.

## M8 evidence · 19 December 2026

**Build.** A clean clone of `a39d851` used checksum-verified packages and Limine. Its ISO SHA-256 was `fced2e2114a369524f1f6a93194c31d7140fa56524f575676522ff832717de27`. See the [UEFI capture](docs/boot-m8.png), [IRQ walkthrough](docs/notes/M8.md) and [reproduction steps](CONTRIBUTING.md#interrupt-controller-checks).

**Controller state.** Run `m8-monitor-yp2v0y5a` checked QEMU's own PIC and LAPIC reports after normal boots under both SeaBIOS and OVMF. The two PICs had bases 0x20 and 0x28 with both masks set to 0xff. The local APIC had TPR 0, spurious register 0x1ff and error vector 0xfe. The I/O APIC reported version 0x20. All 24 pins targeted CPU 0, used vectors 0x30–0x47 and were masked. Pins 5, 9, 10 and 11 were active-high level-triggered. The other pins were active-high edge-triggered. The guest resolved IRQ0 to GSI 2 and rejected conflicting ownership.

**Delivery.** The COM1 test alternated masked and unmasked transmitter-empty events. Cumulative callbacks were 0, 1, 1 and 2. The idle unmasked line on GSI 23 saw no events. Each hardware IRQ entered vector 0x34 and received one EOI after the handler. A nested software interrupt through vector 0xff preserved the outer in-service bit. A separate spurious entry returned with IF restored and no EOI. Both driver registrations were released with the lines masked.

**Additional checks.** Run `m8-extra-r8clf9h1` passed 34 cases covering 64 MiB and 5 GiB guests, two and eight virtual CPUs, debug UBSan cases and 20 consecutive four-CPU delivery checks. Run `m8-spleen-10_69ofq` passed both Spleen boot checks. The harness rejected 24 modified serial logs in `m8-mutant-22vzvpft` and 20 modified interrupt traces in `m8-trace-mutations-tfdnadoh`.

**Limits.** QEMU 8.2.2 TCG reported x2APIC unavailable even with `-cpu max,+x2apic`. Guest runs used xAPIC MMIO. Host tests exercised the x2APIC setup and register selection with mock MSRs, including ISR and IRR lookups for all 256 vectors. Multiple I/O APICs and active-low overrides used synthetic data. Spurious entries were software-triggered. Secondary CPUs remained parked. No hardware or timer-rate tests ran.

**Full regression.** `make -j6 test compdb` finished in 205.23 seconds. Run `20261219T022920Z-y2dp8_8h` passed 116/116 kernel checks. Each SeaBIOS and OVMF pairing with max and qemu64 passed 27 one-CPU tests and four-CPU repeats of topology and IRQ delivery. The eight delivery traces contained 16 hardware UART interrupts and 16 nested software entries. Run `20261219T023228Z-b3_pqk8n` passed eight normal boots, framebuffer comparisons and the GDB breakpoint. Run `20261219T023242Z-7r2xdkkn` detected the deliberately broken entry. Formatting, ELF checks, all 256 vector stubs and host ASan and UBSan tests passed.

## M9 evidence · 19 December 2026

**Build.** A clean clone of `afaf63d` used checksum-verified packages and Limine. Its ISO SHA-256 was `8d60f734906917f43cb2b495f6a27164b0e29ef5cd5ff869f0760fe658180dbd`. See the [UEFI capture](docs/boot-m9.png), [timekeeping notes](docs/notes/M9.md) and [reproduction steps](CONTRIBUTING.md#timekeeping-checks).

**Additional checks.** Run `m9-extra-ql1y_7d8` passed 38 cases, including 64 MiB and 5 GiB, two and eight CPUs, eight debug UBSan boots and 20 four-CPU runs alternating HPET and PIT. Those 20 runs measured 994–1,000 ticks per second and zero ticks while masked. Spleen passed UEFI normal and BIOS debug display checks in `m9-spleen-i6nkf1io`. The harness rejected all 60 modified time logs in `m9-mutants-9yufnzge`.

**RTC experiments.** BIOS and UEFI returned the expected UTC times for sample dates in 2000, 2024, 2038, 2040 and 2080, including two leap days. An additional 2099-12-31 test failed under both firmware paths in `m9-rtc-ou6k5jf1`. In follow-up run `m9-cmos-a7v348tl`, QEMU 8.2.2's monitor read BCD bytes `19 63 11 24` for century, year, month and day with the CPU paused before firmware execution. After boot SeaBIOS still showed 1963-11-24 and OVMF showed 2063-11-24. ChitOS matched each final CMOS reading. Run `m9-rtc-xc6noi_d` contains the successful 2024, 2040 and 2080 probes.

**Limits.** TCG declined CPUID invariant TSC even when explicitly requested. The production guests measured TSC frequency and retained HPET or PIT. A separate disposable build with the invariant feature simulated passed eight TSC tick and callback cases on both reference clocks and firmware paths in `m9-tsc-3gi54aop`. This exercises the switch without establishing hardware invariance. Tests used one active CPU, synthetic data and QEMU only. The PIT fallback requires a sample at least once per 54.9 ms wrap.

**Timer measurements.** Run `20261219T024122Z-g4p5am3d` counted vector 0xf0 over one second, accepted 700–1,300 ticks under TCG, then drained pending delivery for 3 ms before checking the mask. All six QEMU traces independently showed hardware timer entries. Equal-deadline callbacks ran in order, a cancelled callback stayed silent and a rearmed callback fired again.

| Reference | Firmware and CPU | Ticks in one second | Masked for 30 ms | Next 50 ms after unmask |
| --- | --- | ---: | ---: | ---: |
| HPET | SeaBIOS max | 1,000 | 0 | 50 |
| HPET | SeaBIOS qemu64 | 999 | 0 | 51 |
| HPET | OVMF max | 1,000 | 0 | 50 |
| HPET | OVMF qemu64 | 1,000 | 0 | 50 |
| PIT | SeaBIOS max | 994 | 0 | 50 |
| PIT | OVMF max | 994 | 0 | 50 |

**Full regression.** `make -j6 test compdb` finished in 228.50 seconds. Run `20261219T024122Z-g4p5am3d` passed 126/126 kernel checks with host UTC comparisons. Run `20261219T024453Z-l1644jd3` passed eight normal boots, framebuffer comparisons and the GDB breakpoint. Run `20261219T024508Z-m2kv_bzw` detected the deliberately broken entry. Formatting, ELF checks, all 256 vector stubs and host ASan and UBSan tests passed.

## M10 evidence · 19 December 2026

**Build.** A clean clone of `183b834` used verified packages and the pinned Limine release. The interactive ISO SHA-256 was `206c3cfbd46790fa6d982cc75354f569f9bdbc8cf94b8626a474eb1eb643b916`. See the [UEFI capture](docs/boot-m10.png), [input notes](docs/notes/M10.md) and [shell guide](CONTRIBUTING.md#kernel-shell).

**Input.** All four live guests accepted serial `help` and listed ten commands. QEMU monitor key events corrected `cx` to `cpu` with Backspace and keypad Enter. Shift produced `Help` and the shell rejected it as case-sensitive. Serial `ti` plus keyboard `cks` and Enter returned uptime. Each guest reported zero input losses and its QEMU trace contained hardware vectors 0x31 and 0x34. Cancelled and overlong lines containing `panic` returned safely to the prompt. Both deliberate debug panics produced the expected trace and halt address.

**Repeatability.** Run `20261219T025638Z-j3y6011l` captured two prompt glyphs after serial had already sent the full prompt. Bounded waiting for the complete pixel comparison passed all eight cases in `20261219T025724Z-p03495m2` and six UEFI panic repeats in `m10-repeat-u47p02l4`. Run `m10-return-3kseizhc` exposed a stale counter on the second breakpoint test. The test now clears it on entry. The interrupt-stack test clears its observation mask too.

**Reset and limits.** With automatic restart enabled, `m10-reset-99irqwph` checked keyboard cancellation and Caps Lock, then reached a second working prompt under both BIOS and UEFI. An earlier probe, `m10-reset-ucljk67t`, stopped draining the serial socket for 90 ms and hit the bounded COM1 transmit failure. Keep the reader active during output. The two IRQ ownership tests require fresh boots. All device tests used QEMU TCG, with secondary CPUs parked. No physical devices or host disks were tested.

**Additional checks.** Run `m10-return-idzwdrhc` passed all 13 compatible returning tests twice in each firmware session. Run `m10-gates-gh3q4_c8` checked malformed flags, last-token precedence, debug opt-out and two terminal sessions. Run `m10-extra-zw03625b` passed 20 cases covering 64 MiB and 5 GiB, two to eight CPUs, HPET and PIT, debug builds, release panic and repeated interactive boots. Run `20261219T030358Z-5zrkwrzb` passed all eight shell cases with Spleen.

**Missing controller.** With `q35,i8042=off`, ChitOS logged the warning at 33 ms of guest uptime under both SeaBIOS and OVMF. Both guests still processed serial `help`, reported zero keyboard events, declined `reboot` and answered `ticks`.

**Full regression.** `make -j6 test compdb` finished in 276.92 seconds. Run `20261219T030245Z-_c6s3eyh` passed 126/126 kernel checks. Run `20261219T030642Z-6kxvazs9` passed eight unflagged release boots, framebuffer checks and the GDB breakpoint. Run `20261219T030658Z-dqd_75fu` passed eight shell cases. Run `20261219T030718Z-_aiaa3yt` detected the intentionally broken entry. Formatting, ELF checks, 256 vector stubs and host ASan and UBSan tests passed.
