#include "interrupt.h"

.text
// SysV RDI points to GDTR, RSI to IDTR. Entry RSP=8 mod 16. No return
// value. Clobbers RAX and selectors. IF stays clear. No stack change on return.
.global load_tables
.type load_tables,@function
load_tables:
    lgdt (%rdi)
    pushq $KERNEL_CS
    leaq .Lreload(%rip), %rax
    pushq %rax
    lretq
.Lreload:
    movw $KERNEL_DS, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs
    movw $TSS_SEL, %ax
    ltr %ax
    lidt (%rsi)
    retq
.size load_tables, .-load_tables

// Intel SDM vol. 3A ch. 7 and AMD APM vol. 2 ch. 8 (#VC and #SX).
// A 64-bit interrupt gate saves SS:RSP, RFLAGS, CS:RIP and sometimes an
// error. Normalize to two slots below RIP before saving any GPR. IF=0.
.section .rodata.vectors,"a",@progbits
.balign 8
.global vector_entries
vector_entries:
.text
.altmacro
.macro VECTOR n
    .pushsection .rodata.vectors,"a",@progbits
    .quad .Lvector\n
    .popsection
.Lvector\n:
    .if !(\n == 8 || (\n >= 10 && \n <= 14) || \n == 17 || \n == 21 || \n == 29 || \n == 30)
        pushq $0
    .endif
    pushq $\n
    jmp interrupt_common
.endm
.set vec, 0
.rept VECTOR_COUNT
    VECTOR %vec
    .set vec, vec+1
.endr

// Input is the normalized CPU stack. Preserve all GPRs, original RSP and
// flags. SysV C receives RDI=frame, DF clear, RSP aligned to 16 before CALL.
// R12 is callee-saved and holds the exact frame base through the call.
// IRETQ restores the interrupted flags including DF and IF.
.type interrupt_common,@function
interrupt_common:
    cld
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, %r12
    movq %rsp, %rdi
    andq $-16, %rsp
    call interrupt_dispatch
    movq %r12, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $(RIP_OFFSET - VECTOR_OFFSET), %rsp
    iretq
.size interrupt_common, .-interrupt_common
.section .note.GNU-stack,"",@progbits

.text
// SysV entry RSP=8 mod 16, RDI=new PML4 physical address, RSI=aligned stack
// top, RDX=continuation. Replace CR3, RSP and RBP, then call with RSP aligned.
// No return. IF stays clear. The new frame chain ends at the zeroed RBP.
.global switch_vm
.type switch_vm,@function
switch_vm:
    movq %rdi,%cr3
    movq %rsi,%rsp
    xorq %rbp,%rbp
    call *%rdx
    ud2
.size switch_vm, .-switch_vm
