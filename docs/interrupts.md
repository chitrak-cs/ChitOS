# x86-64 interrupt and exception contract

ChitOS enters through Limine with maskable interrupts disabled. The bootstrap processor installs its own tables after initializing serial, the framebuffer and panic stack bounds. M8 first executes STI after the controller setup and route checks. The default release boot halts after diagnostics. Interactive boots leave interrupts enabled while waiting for input.

## Processor and tables

CPUID leaf 0 supplies the maximum basic leaf and the vendor string in EBX, EDX, ECX order. Leaf 1 supplies the display family, model, stepping, APIC, TSC, SSE, PCID, x2APIC, deadline timer, XSAVE and RDRAND. Leaf 7 subleaf 0 supplies SMEP, SMAP and UMIP. Extended leaves 0x80000001 and 0x80000007 supply NX, 1 GiB pages, RDTSCP and invariant TSC. The kernel checks each maximum leaf first. These fields report CPU support. They do not enable the features.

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
| 0x30–0xef | Device vectors in I/O APIC discovery and pin order |
| 0xf0 | Bootstrap local APIC periodic timer |
| 0xf1–0xfd | Reserved for local interrupts and IPIs |
| 0xfe | Local APIC error |
| 0xff | Local APIC spurious vector |

Unused gates lead to a diagnostic panic. The handler table is written only by the bootstrap processor with IF clear. Double fault cannot be overridden.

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

## Device interrupts

The [controller setup](../kernel/arch/x86_64/irq.c) runs on the bootstrap processor with IF clear after the IDT, guarded stacks, VM, heap and ACPI catalog are ready. It remaps the two 8259As to 0x20 and 0x28, then masks all 16 inputs. It installs handlers for the spurious and error vectors before enabling the [local APIC](../kernel/arch/x86_64/lapic.c). LINT inputs and optional LVT sources stay masked. The local timer starts masked until M9 installs its handler. The error LVT uses vector 0xfe. The spurious register selects 0xff and leaves EOI broadcasts enabled.

ChitOS requires the APIC hardware enable bit, matching MADT and APIC base addresses, and an integrated local APIC. CPUID leaf 1 ECX bit 21 selects x2APIC. In that mode a register at byte offset `offset` uses MSR `0x800 + offset / 16`. The x2APIC path issues MFENCE and LFENCE before WRMSR to order earlier stores. The xAPIC path maps one uncached page. Each I/O APIC uses a separate uncached page. The [accessors](../kernel/arch/x86_64/io.h) use aligned 32-bit loads and stores with compiler barriers. The bootstrap CPU holds IF clear across each selector and data window pair.

The [route builder](../kernel/arch/x86_64/routes.c) checks the controller ranges and assigns one vector per pin. An explicit ISA override wins over an identity mapping. Reserved polarity and trigger encodings, conflicting routes, overlapping or wrapping GSI ranges and vector exhaustion stop boot. NMI source pins are reserved and stay masked. The current path supports up to 120 pins per controller and 192 in total. It uses fixed delivery and a physical destination equal to the bootstrap APIC ID, which must match Limine and be below 255. The kernel masks each old entry before writing its new high and low halves and verifies the writable fields by reading them back.

After setup, STI permits maskable interrupts. All device pins remain masked until a driver requests one. The final diagnostic halt uses CLI and HLT. Kernel tests enter with IF clear and opt into interrupts explicitly.

### Local timer

The [timer handler](../kernel/arch/x86_64/time.c) owns vector 0xf0 independently of the I/O APIC. The initial count is loaded after programming periodic mode and the divide-by-16 register. Each entry increments the [timer tick counter](../kernel/time/timers.c), samples monotonic time, runs due callbacks with IF clear, then sends one local EOI. The M8 device counters exclude this local vector. Masking the timer leaves the independent counter running. A pending vector may still arrive just after masking.

### Handler contract

- Use [irq_request](../kernel/include/irq.h) with `irq_isa(n)` or `irq_gsi(n)`. Install one handler per pin. The default request unmasks after publishing the handler. Use `IRQ_START_MASKED` for a separate enable step. The name and context are borrowed until successful release.
- `irq_mask`, `irq_unmask`, `irq_query` and `irq_totals` preserve the incoming IF state. Calls and stray counts accumulate across owners. An interrupt already pending at mask time may still enter the dispatcher. A masked or unowned input increments its stray counter and receives an EOI without a callback.
- Handlers run on the interrupted kernel stack with IF clear. Never sleep, enable interrupts, request or release a line in a handler. Prefer preallocated storage. Only `KM_ATOMIC` is permitted for an unavoidable allocation, and failure must be handled. On this single active CPU all allocator access still requires IF clear. Logging disables interrupts before acquiring its lock and restores IF after releasing it. Panic output bypasses the lock.
- Acknowledge the device before returning. The dispatcher issues one LAPIC EOI after the callback. An APIC error records ESR and receives an EOI. A spurious interrupt only increments the spurious counter. It has no in-service bit to retire.
- Quiesce the device and call `irq_free` with the original context. If the vector is pending or in service, release returns `-IRQ_EBUSY` and retains ownership with the input masked. Allow pending delivery to drain before retrying. A successful release masks the input and clears the callback and borrowed pointers. Invalid arguments return `-IRQ_EINVAL`. A missing line or unmatched owner returns `-IRQ_ENOENT`. Shared handlers and concurrent CPUs require further synchronization.

In the [M10 shell](notes/M10.md), the bootstrap CPU claims ISA IRQ4 for COM1 receive and IRQ1 for the first PS/2 port when its probe succeeds. On QEMU q35 these map to vectors 0x34 and 0x31 respectively. Polled COM1 transmit remains available throughout. Each handler reads at most 64 bytes per entry and queues events with IF clear. The dispatcher sends EOI. The shell owns the lines for the rest of the boot. Use dedicated test images for the two M8 IRQ tests, which need unclaimed lines.

See the [M8 learning note](notes/M8.md) for a worked route and the interrupt delivery checks.

## Specification references

- [Intel SDM, combined revision 090](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf). Volume 2 entries for CPUID, LGDT/LIDT, LTR, RET, SYSRET, IRET, INT, DIV, UD2 and MOV. Volume 3A covers segment descriptors, page-fault exceptions, chapter 7 exception vectors and error codes, section 7.14 interrupt frames and IST, and the 64-bit TSS in the task management chapter.
- [AMD64 APM volume 2, publication 24593 revision 3.42](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/24593.pdf). Chapter 8 covers exception vectors, including #VC and #SX, and section 8.9.4 covers IST.

- [Intel 8259A](https://pdos.csail.mit.edu/6.828/2010/readings/hardware/8259A.pdf), initialization command words ICW1–4 and mask register OCW1.
- [Intel 82093AA](https://www.tvsat.com.pl/pdf/8/82093AA_int.pdf), sections 3.1 and 3.2 on IOREGSEL, IOWIN, IOAPICVER and IOREDTBL.
- Intel SDM revision 090 linked above, volume 3A sections 13.4–13.5, 13.8–13.9 and 13.12 on local APIC registers, delivery, EOI, spurious interrupts and x2APIC ordering.
- [ACPI 6.5-A, section 5.2.12](https://uefi.org/specs/ACPI/6.5_A/05_ACPI_Software_Programming_Model.html) specifies the MADT overrides, INTI flags and NMI sources.
- [PC16550D](https://www.mouser.com/datasheet/2/405/pc16550d-224194.pdf#page=18), interrupt identification table, enable register and transmitter-empty acknowledgement.
