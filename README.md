# ChitOS

ChitOS is an experimental x86-64 operating system written in freestanding C and assembly. It boots through Limine on UEFI and legacy BIOS. The same hybrid ISO runs under both firmware profiles in QEMU.

The kernel now renders boot diagnostics in its own 8×16 bitmap font and reports panic backtraces with function names. M2 is complete. CPU exception handling is next. This is an early kernel without a shell or keyboard input.

![ChitOS framebuffer captured from the M2 UEFI guest](docs/boot.png)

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

Use `make run-bios` for legacy BIOS or `make debug` for a paused guest. Boot messages appear on serial in the launching terminal. The kernel halts after reporting its result.

[Architecture](ARCHITECTURE.md) · [Roadmap and test evidence](ROADMAP.md) · [Build and debugging guide](CONTRIBUTING.md) · [Boot contract](docs/boot-contract.md)

## Licensing

Original ChitOS work is available under the [MIT licence](LICENSE). The Limine bootloader, its protocol header and the optional [Spleen font](third_party/spleen/README.md) retain their upstream licences. Boot images include the loader's redistribution notices.
