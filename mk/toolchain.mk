export PATH := $(CURDIR)/.tools/bin:$(CURDIR)/.tools/limine:/usr/lib/llvm-18/bin:$(PATH)
CC := clang-18
LD := ld.lld-18
READELF := llvm-readelf-18
OBJDUMP := llvm-objdump-18
NM := llvm-nm-18
FORMAT := clang-format-18
XORRISO := xorriso
export QEMU ?= qemu-system-x86_64
export GDB ?= gdb
export NM READELF OBJDUMP
BUILD_ID := $(shell tools/build-id)
CFLAGS := --target=x86_64-unknown-none-elf -std=gnu17 -ffreestanding -fno-builtin \
          -fno-stack-protector -fno-pic -fno-pie -mcmodel=kernel -mno-red-zone \
          -mgeneral-regs-only -fno-omit-frame-pointer -fno-optimize-sibling-calls \
          -fno-asynchronous-unwind-tables -fno-unwind-tables -g -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes \
          -Wmissing-prototypes -Wpointer-arith -Wcast-align -Wimplicit-fallthrough -Wvla -Wframe-larger-than=1024 \
          -Ikernel/include -Ikernel/time -Ikernel/arch/x86_64 -Ithird_party
LDFLAGS := -nostdlib -static -no-pie -z max-page-size=4096 --no-undefined
