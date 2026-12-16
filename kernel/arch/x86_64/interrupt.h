#pragma once
// Shared with entry.S. Byte offsets from the saved-frame pointer.
#define KERNEL_CS 0x08
#define KERNEL_DS 0x10
#define TSS_SEL 0x28
#define VECTOR_OFFSET 120
#define ERROR_OFFSET 128
#define RIP_OFFSET 136
#define FRAME_BYTES 176
#define VECTOR_COUNT 256

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error;
    uint64_t rip, cs, rflags, rsp, ss;
};
_Static_assert(offsetof(struct interrupt_frame, vector) == VECTOR_OFFSET, "saved registers");
_Static_assert(offsetof(struct interrupt_frame, error) == ERROR_OFFSET, "error slot");
_Static_assert(offsetof(struct interrupt_frame, rip) == RIP_OFFSET, "hardware frame");
_Static_assert(sizeof(struct interrupt_frame) == FRAME_BYTES, "interrupt frame");

typedef void (*interrupt_handler)(const struct interrupt_frame *frame);
void interrupt_init(void);
void guarded_ist_init(void);
bool on_df_stack(const struct interrupt_frame *frame);
void interrupt_dispatch(const struct interrupt_frame *frame);
void interrupt_set_handler(uint8_t vector, interrupt_handler handler);
#endif
