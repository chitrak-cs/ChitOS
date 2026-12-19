# Building and testing ChitOS

Run commands from the project root on x86-64 Ubuntu 24.04. Start with the [roadmap](ROADMAP.md) and [architecture](ARCHITECTURE.md). Original ChitOS work is [MIT licensed](LICENSE). Keep upstream notices with their components.

## Environment

The host used on 16 December 2026 already supplied the following base packages. On a fresh Ubuntu installation install missing base packages with the following command.

```sh
sudo apt install clang-18 llvm-18 clang-tidy-18 make git curl xz-utils python3 qemu-system-x86 ovmf seabios gdb xorriso gdisk dosfstools
```

Use the local installation below for the remaining packages. It uses APT's package metadata, checks hashes and extracts only into the project. No global shell configuration changes are needed.

```bash
tools/setup-ubuntu
source tools/env
tools/fetch-limine
tools/check-env
```

The equivalent system packages are `lld-18 clang-format-18 clangd-18 mtools`. The local installer includes the matching gRPC and protobuf libraries for clangd. The project environment takes precedence only in the activated shell. The loader cache and local tools live in `.tools/`. To build offline, retain the verified archive and vendored header. Upgrades must update [the pin](third_party/limine.version) and its corresponding protocol header together.

| Tools | Verified versions |
| --- | --- |
| Clang, LLD, clang-format, clangd, clang-tidy | Ubuntu 18.1.3 |
| llvm-objcopy, llvm-objdump, llvm-readelf, llvm-nm, llvm-addr2line, llvm-strip | Ubuntu 18.1.3 |
| QEMU, GDB, OVMF, SeaBIOS | 8.2.2, 15.1, 2024.02-2ubuntu0.10, 1.16.3-2 |
| Git, GNU Make, Python, curl | 2.43.0, 4.3, 3.12.3, 8.5.0 |
| Limine, xorriso | 12.11.3, 1.5.6 |
| mtools including mformat and mcopy, sgdisk, fsck.fat | 4.0.43, 1.0.10, 4.2 |

UEFI uses `/usr/share/OVMF/OVMF_CODE_4M.fd` read-only and a fresh copy of `/usr/share/OVMF/OVMF_VARS_4M.fd` per guest. Never pass a host disk or writable system firmware file to a test.

## Engineering conventions

Keep hardware access behind architecture helpers. Document units, ownership, lifetime, lock and execution context. Bound hardware waits. Return negative errno values for errors and use NULL for a missing pointer with a separate status when the reason matters. Keep tests deterministic and retain the first failure. Record revision or content identity, command, expected and observed behavior, and untested cases when a milestone closes.

## First boot

With setup complete, run the following from the project root.

```sh
make -j4 all iso compdb
make test
```

The normal build produces `build/kernel.elf`, `build/kernel.map`, `build/chitos.iso` and `build/compile_commands.json`. The compilation database is linked at the root for clangd. `make clean` removes build outputs including logs. `make distclean` also removes local tools and cached downloads. Re-run setup after distclean.

- `make run` boots UEFI. `make run-bios` uses SeaBIOS. Both open the [kernel shell](#kernel-shell). Use `tools/run-qemu run --headless` after `make iso` to check the standard release boot, which halts after diagnostics.
- `make check-elf` inspects the unstripped image, writes `build/kernel.dis` and checks the load headers, request range and memory routines. `make format-check` verifies formatting. `make test-host` runs the formatter, log, framebuffer, physical allocator, virtual reservation, slab, ACPI parser, IRQ routing, mock x2APIC, RTC, clock conversion, callback, key decoding, input queue and console checks with ASan and UBSan.
- `make test` runs both static checks and then boots twice for every firmware and CPU pairing under TCG. Each attempt gets a fresh folder in `build/test-logs/`. A passing serial log contains the matching build ID, firmware, loader, memory and framebuffer fields, then one `CHITOS-M1-BOOT-OK` line, a change of CR3, remaining frame counts, `CHITOS-M5-VM-OK`, `CHITOS-M6-HEAP-OK`, the ACPI report, `CHITOS-M7-ACPI-OK`, the controller report, `CHITOS-M8-IRQ-OK`, clock and UTC reports and `CHITOS-M9-TIME-OK` in order. The monitor must report the kernel stopped at its halt label. The deadline is 20 seconds per guest.
- To reproduce the negative control directly, run `make build/broken/chitos.iso` then `tools/run-qemu broken`. Expect FAIL and exit 1. The `negative` mode used by the suite passes only for that specific silent halt. A timeout, panic, early reset or QEMU error cannot satisfy it.

## Diagnostics and fonts

The default font is [ChitOS](fonts/chitos.hex), drawn as six columns of pixels per glyph. Each hex pair is one row, from the most significant of the six bits on the left to the least significant on the right. The [packer](tools/make-font) adds side bearings and doubles each row vertically to produce an 8×16 PSF2 cell. The 95 printable ASCII characters include a blank space. Other alphabets are outside the current console scope.

Run `make FONT=spleen iso` to use the [Spleen starter font](third_party/spleen/README.md) or `make FONT=chitos iso` to switch back. Pass the same setting to `make run` or `make test` for that build. The first max-CPU test in each firmware profile captures a QEMU screenshot and checks the title and boot, VM, heap, ACPI, IRQ and time markers against the selected font.

Run `make ktest` for the 29 kernel cases. The harness boots each case under both UEFI and BIOS with each of the max and qemu64 CPU profiles. It repeats the ACPI topology and IRQ delivery tests with four virtual CPUs for each pairing. Two additional max-CPU guests disable HPET to exercise PIT timing. The full `make test` includes this 126-guest matrix, eight normal boots, eight shell cases, GDB, the negative control, sanitizer-backed host tests and static image checks.

Each case has its own `build/ktest/NAME/chitos.iso` with a `ktest=NAME` argument. To inspect one from the terminal after building it, run the following BIOS example.

```sh
make build/ktest/pf_selftest/chitos.iso
timeout 20 qemu-system-x86_64 -machine q35,accel=tcg -cpu max -m 512M -smp 1 \
  -nic none -display none -monitor none -serial stdio -no-reboot -boot d \
  -device isa-debug-exit,iobase=0xf4,iosize=4 -cdrom build/ktest/pf_selftest/chitos.iso
```

A successful returning test exits QEMU with status 33. The page fault above deliberately exits with 35. The harness accepts a panic only for the expected case, with the matching reason, register output, trace and failure summary. For CPU faults it additionally checks vector, error, decoded details and a frame at the exact interrupted RIP. For a breakpoint it checks the resumed instruction and the successful return. The host resolves these PCs using `llvm-addr2line-18` and the matching ELF. The result is in each case's `fault-location.txt` under `build/test-logs/`.

The [interrupt contract](docs/interrupts.md) describes the vector map and stack layout. `make check-elf` checks every linked vector stub, including the hardware error-code convention and the branch to the common entry.

The debug kernel uses Clang's minimal non-recovering UBSan runtime hooks. The two-pass link generates the symbol table with `tools/symbols`. For an unsymbolized address, use `llvm-addr2line-18 -f -e build/kernel.elf ADDRESS` with the matching ELF. Use `build/debug/kernel.elf` for the overflow test.

## Physical memory checks

The serial log includes each copied range, byte totals by Limine type, bitmap location and capacity in 4 KiB frames. The harness recomputes the expected pool size from the ranges for normal and kernel-test boots. Only the summary appears on the framebuffer.

Run `make test-host` for sanitized map validation, address round trips, sparse-memory cases and 20,000 allocator operations with a fixed seed. Run `make ktest` for the guest checks. To inspect an individual case, substitute one of these names for `pf_selftest` in both commands above.

| Case | Required result |
| --- | --- |
| `pmm_exhaust` | The next allocation returns −12, the restored count matches the free frames after the VM switch, and QEMU exits with 33 |
| `pmm_runs` | Seven frames aligned to 2 MiB are reused with all 28,672 bytes zeroed. QEMU exits with 33 |
| `pmm_double_free` | Debug build panics at the repeated physical address with a trace through `free_frames`. QEMU exits with 35 |

The [M4 notes](docs/notes/M4.md) cover the API and the [handoff contract](docs/boot-contract.md) records active reservations. For extra BIOS coverage, change `-m 512M` to `-m 64M` or `-m 5G` in the standalone exhaustion test. The latter exercises frames above 4 GiB.

## Virtual memory checks

Use `make ktest` or substitute a case below in the standalone commands above. The harness compares the announced root with the active CR3 and checks the remaining frame count. It also compares the post-switch marker against the selected font in the two normal display captures.

| Case | Expected outcome |
| --- | --- |
| `vm_layout` | Kernel symbols, permissions, direct aliases, framebuffer, large pages and all stack guards agree with the [layout](docs/memory-layout.md) |
| `vm_mapping` | Map, protect, remap, flush and unmap work. A cross-page uncached MMIO reservation is removed without touching registers. Free frames return to baseline |
| `text_selftest` | Supervisor write to text faults with error 3 |
| `nx_selftest` | Data fetch faults with error 17 at the ELF symbol nx_target |
| `guard_selftest` | Bootstrap guard read faults with error 0 |
| `df_selftest` | Stack overflow reaches IST1. QEMU records nested page faults then vector 8 in interrupts.log |

The first two cases exit with 33 and the four deliberate faults exit with 35. The harness also tests rollback after a partial page-table allocation in `pmm_exhaust`. The host sanitizer suite covers virtual reservation alignment, overflow, fragmentation, exhaustion and reuse.

## Heap checks

Run `make test-host` to exercise normal and debug slab layouts against three mock pages under ASan and UBSan. The tests check each class through exhaustion, inspect freed bytes, corrupt both guards, and verify cache counters, alignment and reuse. Run `make ktest` for the [heap tests](kernel/mm/heap_tests.c) as part of the full kernel matrix. For a single case substitute its name for `pf_selftest` in both commands above.

| Case | Required result |
| --- | --- |
| `heap_contract` | Named caches reuse slots. A 64 KiB kmalloc buffer has contiguous frames. A fragmented vmalloc buffer verifies its contents and unmaps on release |
| `heap_stress` | Seed 0xc41706, 100,000 operations across 1 to 65,536 bytes. Every buffer verifies and the initial free count is restored |
| `heap_double_free` | Debug build reports a repeated free in km32 and a trace through kfree |
| `heap_redzone` | Debug build reports a one-byte overrun in km32 and a trace through kfree |

The first two cases exit with status 33. The debug cases require status 35 with the specific panic. The existing `pmm_exhaust` case also forces a two-page vmalloc to fail partway through and checks that the frame and virtual reservation are reusable. Normal boots allocate and release a small object before emitting the heap marker. See the [heap notes](docs/notes/M6.md) for the allocation contract.

## Source debugging

Run `make debug` and paste the printed GDB command into a second terminal at the project root. It supplies the matching low-optimization ELF and connects to that session's private Unix socket. For a terminal-only session use `make build/debug/chitos.iso` then `tools/run-qemu debug --headless`. The script uses a hardware breakpoint before Limine loads the image. Inspect `info registers`, `bt` or `list` at the stop. Close the VM after debugging.

The automated GDB test uses the normal `build/kernel.elf` with full symbols and the same [entry script](tools/entry.gdb). Explicit `-x` loading needs no trust changes. For optional GDB auto-loading, review the script first, symlink it to the ELF's absolute filename with `-gdb.gdb` appended and allow only that script with `add-auto-load-safe-path` in your personal GDB configuration. Since the script expects an attached guest, use explicit loading after connecting unless you also arrange the connection before auto-load. The supplied `-nx` invocation ignores personal initialization files.

## ACPI checks

Run `make test-host` for the [mock firmware tests](tests/host/acpi.c). Run `make ktest` for both [guest cases](kernel/acpi/tests.c) and the four-CPU checks. To inspect the four-CPU BIOS result directly, use the following commands after loading `tools/env`.

```bash
make build/ktest/acpi_topology/chitos.iso
timeout 20 qemu-system-x86_64 -machine q35,accel=tcg -cpu max -m 512M -smp 4 \
  -nic none -display none -monitor none -serial stdio -no-reboot -boot d \
  -device isa-debug-exit,iobase=0xf4,iosize=4 -cdrom build/ktest/acpi_topology/chitos.iso
```

Expect `ACPI RSDT / CPUs=4 IOAPIC=1 HPET=1 MCFG=1`, the IRQ0 override to GSI 2, and `KTEST acpi_topology PASS`. The OVMF runs select the XSDT. The guest compares enabled APIC IDs with Limine and checks permissions on every catalog page. For the corruption test substitute `acpi_corrupt` in both commands. Expect rejection of a bad checksum and a zero-length record in a private copy, followed by successful parsing of the original. Both tests exit with status 33. The [ACPI notes](docs/notes/M7.md) explain the table fields and current limits.

## Interrupt controller checks

Run `make test-host` for synthetic MADT routes, invalid ranges, interrupt exclusion during logging and the mock x2APIC register interface. Run `make ktest` for the [guest cases](kernel/arch/x86_64/irq_tests.c). To inspect an individual delivery trace, run the following from the project root after loading `tools/env`.

```bash
make build/ktest/irq_delivery/chitos.iso
trace=$(mktemp build/irq-trace.XXXXXXXX)
timeout 20 qemu-system-x86_64 -machine q35,accel=tcg -cpu max -m 512M -smp 1 \
  -nic none -display none -monitor none -serial stdio -no-reboot -boot d \
  -device isa-debug-exit,iobase=0xf4,iosize=4 -cdrom build/ktest/irq_delivery/chitos.iso \
  -d int -D "$trace"
status=$?
test "$status" -eq 33
grep -E 'v=(34|ff) e=0000 i=[01] cpl=0 IP=0008:ffffffff8' "$trace"
```

Expect the serial line `IRQ COM1 hits=0,1,1,2 eoi=2 nested_spurious=2 idle=0 released=1` and a passing summary. The trace must show two pairs of vector 34 with i=0 and vector ff with i=1. The harness saves these traces under each delivery case as `interrupts.log`. Substitute `irq_contract` in the build and boot commands for the route, ownership and spurious checks. Expect `IRQ spurious=1 eoi=0 IF restored` and status 33 for that case.

The serial controller report identifies the actual local APIC mode. Check the CPUID line even when using `-cpu max`. The [interrupt contract](docs/interrupts.md#device-interrupts) and [learning note](docs/notes/M8.md) explain what these probes exercise.

## Timekeeping checks

Run `make test-host` for counter rollover, fractional conversion, TSC selection, synthetic CMOS formats, timer queues and mock x2APIC timer registers. Run `make ktest` for the [timer guests](kernel/arch/x86_64/time_tests.c). To measure the BIOS guest directly, load `tools/env` and run the following commands.

```bash
make build/ktest/time_ticks/chitos.iso
trace=$(mktemp build/time-trace.XXXXXXXX)
timeout 20 qemu-system-x86_64 -machine q35,accel=tcg -cpu max -m 512M -smp 1 \
  -rtc base=utc,clock=host -nic none -display none -monitor none -serial stdio \
  -no-reboot -boot d -device isa-debug-exit,iobase=0xf4,iosize=4 \
  -cdrom build/ktest/time_ticks/chitos.iso -d int -D "$trace"
status=$?
test "$status" -eq 33
grep -c 'v=f0 e=0000 i=0 cpl=0 IP=0008:ffffffff8' "$trace"
```

Use `-machine q35,accel=tcg,hpet=off` to select PIT. The guest reports its reference and selected source separately. On a CPU advertising invariant TSC, expect the calibrated TSC to take over. Check the following evidence.

- `time_ticks` measures 1.000–1.100 seconds of monotonic time. Accept 700–1,300 delivered ticks for a 1 kHz target. TCG may coalesce events if the host deschedules the guest. After a 3 ms drain interval the count must stay constant for 30 ms masked, then advance within 50 ms of unmasking. The trace must include at least the measured and resumed entries combined.
- `time_callbacks` checks equal-deadline ordering, cancellation, rearming, interrupt state and a minimum elapsed delay. Use its name in place of `time_ticks` in both build and boot commands. Expect `TIME callbacks FIFO=121 cancelled=1 rearmed=1 IF=0`.
- The harness compares the RTC timestamp with the host UTC interval around each guest, allowing two seconds on either side. This handles second truncation and a boot spanning midnight. It also checks that numeric log timestamps never decrease after initialization.

Both guest cases return status 33. See the [timekeeping notes](docs/notes/M9.md) for limits and [milestone evidence](ROADMAP.md) for results.

## Kernel shell

Use `make run` or `make run-bios` for a graphical guest. For a terminal-only session after loading `tools/env`, run the following.

```bash
make shell-iso
tools/run-qemu run --shell --headless
```

Append `--bios` for SeaBIOS. The interactive ISO uses the release kernel with `kshell=on` in the generated Limine configuration. The unflagged release image halts after diagnostics. Debug builds enable the shell by default. The last exact `kshell=on` or `kshell=off` token wins. Keep the debug console private. Anyone with input access can stop the kernel.

Type `help` at `chitos>`. The terminal and guest keyboard share one case-sensitive line of up to 63 printable ASCII characters. Backspace edits the line. Ctrl+U or guest Ctrl+C cancels it. A host terminal can intercept Ctrl+C. An overlong line or lost input discards the command through the next Enter or cancellation.

- `mem`, `irq`, `cpu`, `acpi` and `ticks` report memory, active routes and counters, processor features, firmware tables and elapsed time.
- `log` replays up to 4 KiB of recent output. `ktest console_selftest` demonstrates a returning kernel test. Fault tests can end the session. Run `irq_contract` and `irq_delivery` in their [dedicated boot images](#interrupt-controller-checks) before the input drivers own the lines.
- `panic` halts with a trace. `reboot` requests an i8042 reset, which exits QEMU under `-no-reboot`. Without the controller, use the serial terminal and close QEMU from the host.

`make test-shell` runs four interactive guests across both firmware and CPU profiles. It sends serial commands, injects PS/2 input through the QEMU monitor, edits input, combines both sources in one command, repeats breakpoint and interrupt-stack tests, checks pixels and IRQ traces, and requests a reset. Two more guests use `q35,i8042=off` and require a warning by two seconds of guest uptime plus responsive serial input. Two debug guests verify panic traces and the halt address. Each guest has a 20-second deadline. Inspect `serial.log`, `screen.ppm` and the live guests' `interrupts.log` in the reported run directory.

When scripting an interactive guest, keep the serial reader running as the guest prints. A blocked QEMU serial backend can trip the bounded COM1 transmit wait. See the [input notes](docs/notes/M10.md#serial-backpressure) for the observed failure and diagnostic.
