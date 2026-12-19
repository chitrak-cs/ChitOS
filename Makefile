.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
include mk/toolchain.mk
SOURCES := kernel/core/main.c kernel/arch/x86_64/early.c kernel/lib/memory.c kernel/lib/format.c \
           kernel/core/log.c kernel/core/console.c kernel/arch/x86_64/snapshot.c \
           kernel/core/ktest.c kernel/core/panic.c kernel/core/ubsan.c kernel/arch/x86_64/cpu.c \
           kernel/arch/x86_64/tables.c kernel/arch/x86_64/exceptions.c kernel/arch/x86_64/fault_tests.c
SOURCES += kernel/core/boot.c kernel/mm/bootmem.c kernel/mm/pmm.c kernel/mm/pmm_tests.c
SOURCES += kernel/mm/ranges.c kernel/mm/vm.c kernel/arch/x86_64/paging.c kernel/arch/x86_64/vm_tests.c
SOURCES += kernel/mm/slab.c kernel/mm/heap.c kernel/mm/heap_tests.c
SOURCES += kernel/acpi/parse.c kernel/acpi/init.c kernel/acpi/tests.c
SOURCES += kernel/arch/x86_64/lapic.c kernel/arch/x86_64/routes.c kernel/arch/x86_64/irq.c
SOURCES += kernel/arch/x86_64/irq_tests.c
SOURCES += kernel/time/clock.c kernel/time/rtc.c kernel/time/timers.c kernel/arch/x86_64/time.c
SOURCES += kernel/arch/x86_64/time_tests.c
SOURCES += kernel/arch/x86_64/input.c kernel/input/keys.c kernel/input/queue.c
SOURCES += kernel/core/kshell.c
FONT ?= chitos
ifeq ($(FONT),chitos)
FONT_FILE := build/chitos.psf
else ifeq ($(FONT),spleen)
FONT_FILE := third_party/spleen/spleen.psf
else
$(error FONT must be chitos or spleen)
endif
LINKER := kernel/arch/x86_64/linker.ld
LOADER := .tools/limine
.PHONY: all iso run run-bios debug test test-host clean distclean compdb format-check check-elf FORCE
all: build/kernel.elf
iso: build/chitos.iso

build/id.h: FORCE
	@mkdir -p build
	@echo '#define CHITOS_BUILD_ID "$(BUILD_ID)"' > $@.new
	@echo '#define CHITOS_FONT "$(FONT)"' >> $@.new
	@cmp -s $@.new $@ || mv $@.new $@

# Keep the normal, debugger and deliberately broken builds independent.
build/chitos.psf: fonts/chitos.hex tools/make-font
	@mkdir -p build
	tools/make-font $@

build/font.o: kernel/core/font.S $(FONT_FILE) Makefile build/id.h
	@mkdir -p build
	$(CC) --target=x86_64-unknown-none-elf -g -DFONT_FILE='"$(FONT_FILE)"' -c $< -o $@

build/entry.o: kernel/arch/x86_64/entry.S kernel/arch/x86_64/interrupt.h Makefile
	@mkdir -p build
	$(CC) --target=x86_64-unknown-none-elf -g -c $< -o $@

define variant
$(1)/objects := $$(patsubst %.c,$(1)/%.o,$$(SOURCES))
$(1)/%.o: %.c Makefile mk/toolchain.mk build/id.h
	@mkdir -p $$(@D)
	$$(CC) $$(CFLAGS) $(2) -include build/id.h -MMD -MP -MJ $$@.json -c $$< -o $$@
$(1)/pass1.elf: $$($(1)/objects) build/font.o build/entry.o $$(LINKER)
	$$(LD) $$(LDFLAGS) -T $$(LINKER) -o $$@ $$($(1)/objects) build/font.o build/entry.o
$(1)/symbols.o: $(1)/pass1.elf tools/symbols
	tools/symbols $$< > $(1)/symbols.S
	$$(CC) --target=x86_64-unknown-none-elf -c $(1)/symbols.S -o $$@
$(1)/kernel.elf: $$($(1)/objects) build/font.o build/entry.o $$(LINKER) $(1)/symbols.o
	$$(LD) $$(LDFLAGS) -T $$(LINKER) -Map=$(1)/kernel.map -o $$@ $$($(1)/objects) build/font.o build/entry.o $(1)/symbols.o
$(1)/chitos.iso: $(1)/kernel.elf boot/limine.conf $$(LOADER)/version tools/make-iso LICENSE third_party/spleen/LICENSE
	XORRISO=$$(XORRISO) tools/make-iso $(1)
-include $$($(1)/objects:.o=.d)
endef
$(eval $(call variant,build,-O2))
$(eval $(call variant,build/debug,-Og -DCHITOS_DEBUG -DCHITOS_UBSAN -fsanitize=undefined -fsanitize-minimal-runtime -fno-sanitize-recover=all))
$(eval $(call variant,build/broken,-O2 -DCHITOS_BROKEN_ENTRY))

KTESTS := console_selftest panic_selftest ubsan_selftest tables_selftest bp_selftest \
          ud_selftest de_selftest pf_selftest gp_selftest selector_selftest pmm_exhaust pmm_runs pmm_double_free
KTESTS += vm_layout vm_mapping text_selftest nx_selftest guard_selftest df_selftest
KTESTS += heap_stress heap_contract heap_double_free heap_redzone
KTESTS += acpi_topology acpi_corrupt
KTESTS += irq_contract irq_delivery
KTESTS += time_ticks time_callbacks
DEBUG_TESTS := ubsan_selftest pmm_double_free heap_double_free heap_redzone
$(foreach name,$(DEBUG_TESTS),build/ktest/$(name)/kernel.elf): build/debug/kernel.elf
	@mkdir -p $(@D)
	cp $< $@
build/ktest/%/kernel.elf: build/kernel.elf
	@mkdir -p $(@D)
	cp $< $@
.PRECIOUS: build/ktest/%/kernel.elf
build/ktest/%/chitos.iso: build/ktest/%/kernel.elf boot/limine.conf $(LOADER)/version tools/make-iso LICENSE third_party/spleen/LICENSE
	XORRISO=$(XORRISO) tools/make-iso $(@D) $*
.PHONY: ktest
ktest: $(foreach name,$(KTESTS),build/ktest/$(name)/chitos.iso)
	tools/run-qemu ktest

$(LOADER)/version: tools/fetch-limine third_party/limine.version third_party/limine.h
	tools/fetch-limine
compdb: $(build/objects)
	@python3 -c 'import json,sys; print(json.dumps([json.loads(open(f).read().strip().rstrip(",")) for f in sys.argv[1:]],indent=2))' $(addsuffix .json,$^) > build/compile_commands.json
	@ln -sfn build/compile_commands.json compile_commands.json
format-check:
	$(FORMAT) --dry-run --Werror $(SOURCES) kernel/acpi/*.h kernel/time/*.h kernel/input/*.h kernel/mm/*.h kernel/include/*.h kernel/arch/x86_64/*.h tests/host/*.c
.PHONY: shell-iso
shell-iso: build/shell/chitos.iso
build/shell/kernel.elf: build/kernel.elf
	@mkdir -p $(@D)
	cp $< $@
build/shell/chitos.iso: build/shell/kernel.elf boot/limine.conf $(LOADER)/version tools/make-iso LICENSE third_party/spleen/LICENSE
	XORRISO=$(XORRISO) tools/make-iso $(@D) --shell
run: shell-iso
	tools/run-qemu run --shell
run-bios: shell-iso
	tools/run-qemu run --shell --bios
debug: build/debug/chitos.iso
	tools/run-qemu debug
test-host: build/chitos.psf
	@mkdir -p build
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include tests/host/format.c kernel/lib/format.c -o build/test-format
	build/test-format
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include -Ithird_party tests/host/console.c kernel/core/console.c kernel/core/log.c kernel/lib/format.c -o build/test-console
	build/test-console
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include -Ithird_party tests/host/pmm.c kernel/mm/bootmem.c kernel/mm/pmm.c -o build/test-pmm
	build/test-pmm
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include -Ithird_party tests/host/ranges.c kernel/mm/ranges.c -o build/test-ranges
	build/test-ranges
	for mode in normal debug; do \
		extra=""; if [ "$$mode" = debug ]; then extra=-DCHITOS_DEBUG; fi; \
		$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $$extra -iquote kernel/include -Ithird_party tests/host/slab.c kernel/mm/slab.c -o build/test-slab-$$mode && build/test-slab-$$mode || exit 1; \
	done
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include -Ithird_party tests/host/acpi.c kernel/acpi/parse.c -o build/test-acpi
	build/test-acpi
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include -iquote kernel/arch/x86_64 -Ithird_party tests/host/irq.c kernel/arch/x86_64/routes.c kernel/arch/x86_64/lapic.c -o build/test-irq
	build/test-irq
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include -iquote kernel/time tests/host/time.c kernel/time/clock.c kernel/time/rtc.c kernel/time/timers.c -o build/test-time
	build/test-time
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include -iquote kernel/input tests/host/input.c kernel/input/keys.c kernel/input/queue.c -o build/test-input
	build/test-input
check-elf: all
	$(READELF) -lW build/kernel.elf
	$(OBJDUMP) -d build/kernel.elf > build/kernel.dis
	tools/check-elf build/kernel.elf
.PHONY: test-shell
test-shell: shell-iso build/debug/chitos.iso
	tools/run-qemu shell
test: test-host ktest iso shell-iso build/debug/chitos.iso build/broken/chitos.iso check-elf format-check
	tools/run-qemu test
	tools/run-qemu shell
	tools/run-qemu negative
clean:
	@python3 -c 'from pathlib import Path; import shutil; p=Path("build"); p.exists() and shutil.rmtree(p); c=Path("compile_commands.json"); c.is_symlink() and c.unlink()'
distclean: clean
	@python3 -c 'from pathlib import Path; import shutil; p=Path(".tools"); p.exists() and shutil.rmtree(p)'
