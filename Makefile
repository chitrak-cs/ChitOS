.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
include mk/toolchain.mk
SOURCES := kernel/core/main.c kernel/arch/x86_64/early.c kernel/lib/memory.c kernel/lib/format.c \
           kernel/core/log.c kernel/core/console.c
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

define variant
$(1)/objects := $$(patsubst %.c,$(1)/%.o,$$(SOURCES))
$(1)/%.o: %.c Makefile mk/toolchain.mk build/id.h
	@mkdir -p $$(@D)
	$$(CC) $$(CFLAGS) $(2) -include build/id.h -MMD -MP -MJ $$@.json -c $$< -o $$@
$(1)/kernel.elf: $$($(1)/objects) build/font.o $$(LINKER)
	$$(LD) $$(LDFLAGS) -T $$(LINKER) -Map=$(1)/kernel.map -o $$@ $$($(1)/objects) build/font.o
$(1)/chitos.iso: $(1)/kernel.elf boot/limine.conf $$(LOADER)/version tools/make-iso LICENSE third_party/spleen/LICENSE
	XORRISO=$$(XORRISO) tools/make-iso $(1)
-include $$($(1)/objects:.o=.d)
endef
$(eval $(call variant,build,-O2))
$(eval $(call variant,build/debug,-Og))
$(eval $(call variant,build/broken,-O2 -DCHITOS_BROKEN_ENTRY))

$(LOADER)/version: tools/fetch-limine third_party/limine.version third_party/limine.h
	tools/fetch-limine
compdb: $(build/objects)
	@python3 -c 'import json,sys; print(json.dumps([json.loads(open(f).read().strip().rstrip(",")) for f in sys.argv[1:]],indent=2))' $(addsuffix .json,$^) > build/compile_commands.json
	@ln -sfn build/compile_commands.json compile_commands.json
format-check:
	$(FORMAT) --dry-run --Werror $(SOURCES) kernel/include/*.h
run: iso
	tools/run-qemu run
run-bios: iso
	tools/run-qemu run --bios
debug: build/debug/chitos.iso
	tools/run-qemu debug
test-host:
	@mkdir -p build
	$(CC) -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -iquote kernel/include tests/host/format.c kernel/lib/format.c -o build/test-format
	build/test-format
check-elf: all
	$(READELF) -lW build/kernel.elf
	$(OBJDUMP) -d build/kernel.elf > build/kernel.dis
	tools/check-elf build/kernel.elf
test: test-host iso build/broken/chitos.iso check-elf format-check
	tools/run-qemu test
	tools/run-qemu negative
clean:
	@python3 -c 'from pathlib import Path; import shutil; p=Path("build"); p.exists() and shutil.rmtree(p); c=Path("compile_commands.json"); c.is_symlink() and c.unlink()'
distclean: clean
	@python3 -c 'from pathlib import Path; import shutil; p=Path(".tools"); p.exists() and shutil.rmtree(p)'
