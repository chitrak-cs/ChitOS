# x86-64 exception contract

ChitOS enters through Limine with maskable interrupts disabled. The bootstrap processor installs its own tables after initializing serial, the framebuffer and panic stack bounds. No M3 path executes STI. Normal boot still halts after the diagnostics.

## Processor and tables

CPUID leaf 0 supplies the maximum basic leaf and the vendor string in EBX, EDX, ECX order. Leaf 1 supplies the display family, model, stepping, TSC, SSE, PCID, x2APIC, deadline timer, XSAVE and RDRAND. Leaf 7 subleaf 0 supplies SMEP, SMAP and UMIP. Extended leaves 0x80000001 and 0x80000007 supply NX, 1 GiB pages, RDTSCP and invariant TSC. The kernel checks each maximum leaf first. These fields report CPU support. They do not enable the features.

| GDT offset | Entry |
| --- | --- |
| 0x00 | Null |
| 0x08 | Ring 0 long-mode code |
| 0x10 | Ring 0 data and stack |
| 0x18 | Ring 3 data, future selector 0x1b |
| 0x20 | Ring 3 long-mode code, future selector 0x23 |
| 0x28–0x37 | 16-byte descriptor for the bootstrap processor's 104-byte TSS |

The user data descriptor precedes user code for the future SYSRET selector calculation. LGDT replaces the table pointer, a far return reloads CS and explicit loads refresh the remaining segment registers. LTR selects the TSS. RSP0 stays unused until the kernel supports privilege changes. The I/O bitmap begins beyond the TSS limit. LIDT installs 256 present, DPL 0 interrupt gates using selector 0x08.

| Vectors | Assignment |
| --- | --- |
| 0x00–0x1f | Architectural exceptions, NMI and reserved slots |
| 0x20–0x2f | Reserved for the legacy PIC |
| 0x30–0xef | Future device interrupts |
| 0xf0–0xfe | Future interprocessor interrupts |
| 0xff | Future local APIC spurious vector |

Unused gates lead to a diagnostic panic. The PIC and APIC are not reprogrammed in M3. The temporary handler table is written only by the bootstrap processor with IF clear. Double fault cannot be overridden.

## Saved frame

A 64-bit interrupt gate pushes SS, RSP, RFLAGS, CS and RIP. Vectors 8, 10–14, 17, 21, 29 and 30 also have a CPU error slot when raised by the corresponding fault. The last two cover AMD #VC and #SX. For every other vector the stub adds zero. Never emulate an error-code exception with a software INT, which does not create that slot.

The stub pushes the vector and general registers. The following byte offsets are relative to the pointer passed to C. Each field occupies eight bytes.

| Offset | Fields in increasing address order |
| --- | --- |
| 0–56 | R15, R14, R13, R12, R11, R10, R9, R8 |
| 64–112 | RDI, RSI, RBP, RDX, RCX, RBX, RAX |
| 120, 128 | Vector, error |
| 136–168 | RIP, CS, RFLAGS, RSP, SS |

The [shared header](../kernel/arch/x86_64/interrupt.h) asserts the hardware boundary and 176-byte size. The [entry code](../kernel/arch/x86_64/entry.S) clears DF for C, preserves the frame base in R12, and aligns RSP to 16 bytes before CALL. A returning handler restores the exact frame and general registers, removes the vector and error, and executes IRETQ. INT3 returns to the next instruction. Faults report the address of the instruction itself.

## Fault handling

The dispatcher captures CR2 before printing anything. A page fault reports its access bits and fault address. Selector errors distinguish GDT, LDT and IDT indices and the external bit. Error zero means there is no selector to decode. An unhandled exception uses the lock-independent panic path, prints the saved machine state, and starts its trace at the exact interrupted RIP. Subsequent entries use return addresses from the bounded boot frame chain.

Each emergency stack uses 16 KiB of early static storage before M5 switches to [guarded stacks](memory-layout.md#stacks). IST1 handles double fault, IST2 handles NMI and IST3 handles machine check. The test suite enters vectors 2 and 18 using software interrupts and verifies where the frame landed. M5 separately forces a double fault by pushing into the bootstrap guard with an exhausted stack. Supervisor page faults always panic. The M18 user-fault hook currently declines all faults.

## Specification references

- [Intel SDM, combined revision 090](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf). Volume 2 entries for CPUID, LGDT/LIDT, LTR, RET, SYSRET, IRET, INT, DIV, UD2 and MOV. Volume 3A covers segment descriptors, page-fault exceptions, chapter 7 exception vectors and error codes, section 7.14 interrupt frames and IST, and the 64-bit TSS in the task management chapter.
- [AMD64 APM volume 2, publication 24593 revision 3.42](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/24593.pdf). Chapter 8 covers exception vectors, including #VC and #SX, and section 8.9.4 covers IST.
