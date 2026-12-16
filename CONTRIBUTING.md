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

- `make run` boots UEFI. `make run-bios` uses SeaBIOS. Read the banner in the launching terminal. M1 stops after the marker. Close the VM or press Ctrl+C. Without a display, use `tools/run-qemu run --headless` after building the ISO.
- `make check-elf` inspects the unstripped image, writes `build/kernel.dis` and checks the load headers, request range and memory routines. `make format-check` verifies formatting. `make test-host` is reserved for M2.
- `make test` runs both static checks and then boots twice for every firmware and CPU pairing under TCG. Each attempt gets a fresh folder in `build/test-logs/`. A passing serial log contains the matching build ID, firmware, loader, memory and framebuffer fields, then exactly one complete `CHITOS-M1-BOOT-OK` line. The monitor must report the kernel stopped at its halt label. The deadline is 20 seconds per guest.
- To reproduce the negative control directly, run `make build/broken/chitos.iso` then `tools/run-qemu broken`. Expect FAIL and exit 1. The `negative` mode used by the suite passes only for that specific silent halt. A timeout, panic, early reset or QEMU error cannot satisfy it.

## Source debugging

Run `make debug` and paste the printed GDB command into a second terminal at the project root. It supplies the matching low-optimization ELF and connects to that session's private Unix socket. For a terminal-only session use `make build/debug/chitos.iso` then `tools/run-qemu debug --headless`. The script uses a hardware breakpoint before Limine loads the image. Inspect `info registers`, `bt` or `list` at the stop. Close the VM after debugging.

The automated GDB test uses the normal `build/kernel.elf` with full symbols and the same [entry script](tools/entry.gdb). Explicit `-x` loading needs no trust changes. For optional GDB auto-loading, review the script first, symlink it to the ELF's absolute filename with `-gdb.gdb` appended and allow only that script with `add-auto-load-safe-path` in your personal GDB configuration. Since the script expects an attached guest, use explicit loading after connecting unless you also arrange the connection before auto-load. The supplied `-nx` invocation ignores personal initialization files.
