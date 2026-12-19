# ChitOS

ChitOS is an experimental x86-64 operating system written in freestanding C and assembly. It boots through Limine on UEFI and legacy BIOS. The same hybrid ISO runs under both firmware profiles in QEMU.

ChitOS displays boot diagnostics in its own 8×16 bitmap font. It installs its own CPU tables, reports exceptions with registers and named stack frames, and can resume after a handled breakpoint. Its physical memory allocator supplies 4 KiB frames and aligned contiguous runs, with optional zeroing. ChitOS runs on its own page tables with protected code, non-executable data and guarded stacks. Its heap combines small object caches, contiguous allocations and virtual buffers. It reads ACPI tables to identify CPUs, interrupt routes, timers and PCI configuration ranges. It routes device interrupts through the I/O APIC and counts deliveries per line. The kernel timestamps logs, reads the UTC clock and runs timer callbacks. The kernel debug shell accepts input from the PS/2 keyboard and the serial terminal.

![ChitOS kernel shell showing help in the M10 UEFI guest](docs/boot-m10.png)

## Quick start

Install the [Ubuntu 24.04 prerequisites](CONTRIBUTING.md#environment), then run these commands from the repository root.

```bash
tools/setup-ubuntu
source tools/env
tools/fetch-limine
tools/check-env
make -j4 iso
make test
make run
```

At `chitos>`, type `help` in the QEMU window or the launching terminal. Try `mem`, `ticks` and `irq` to inspect the running kernel. The `reboot` command ends the QEMU session because the launcher disables automatic restarts.

`make run` boots UEFI. Use `make run-bios` for legacy BIOS or `make debug` for a paused guest. Both run targets build the interactive image at `build/shell/chitos.iso`. The standard release image at `build/chitos.iso` halts after boot diagnostics. See [shell options and tests](CONTRIBUTING.md#kernel-shell).

[Architecture](ARCHITECTURE.md) · [Roadmap and test evidence](ROADMAP.md) · [Build and debugging guide](CONTRIBUTING.md) · [Boot contract](docs/boot-contract.md) · [Exception handling](docs/interrupts.md) · [Physical memory](docs/notes/M4.md) · [Virtual memory](docs/memory-layout.md) · [Kernel heap](docs/notes/M6.md) · [ACPI tables](docs/notes/M7.md) · [Interrupt routing](docs/notes/M8.md) · [Timekeeping](docs/notes/M9.md) · [Input and shell](docs/notes/M10.md)

## Licensing

Original ChitOS work is available under the [MIT licence](LICENSE). The Limine bootloader, its protocol header and the optional [Spleen font](third_party/spleen/README.md) retain their upstream licences. Boot images include the loader's redistribution notices.
