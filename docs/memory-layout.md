# ChitOS virtual memory

ChitOS uses four levels of x86-64 paging. The [linker](../kernel/arch/x86_64/linker.ld) supplies the actual image boundaries. The [VM interface](../kernel/include/vm.h) fixes the following windows. Ends in this table are exclusive.

| Start | End | Use |
| --- | --- | --- |
| 0 | `0x1000` | Unmapped null page |
| `0x1000` | `0x0000800000000000` | Future process mappings. Empty at normal boot |
| Limine HHDM offset | `0xffffc00000000000` | Sparse direct map, bounded at boot |
| `0xffffc00000000000` | `0xffffc10000000000` | 1 TiB for stacks, vmalloc, ACPI tables and explicit device mappings |
| `0xffffffff80000000` | `__kernel_end` | Kernel image, limited to the first 512 MiB of the top 2 GiB |
| `0xffffffffa0000000` | Top of address space | Reserved for M14 modules |

## Mapping policy

The bootstrap CPU requires NX, PGE and PAT. It builds an independent PML4 from zeroed M4 frames, checks that the direct map fits below the fixed window, preserves the loader's active cache types, sets EFER.NXE, CR0.WP and CR4.PGE, then switches CR3 and RSP in [assembly](../kernel/arch/x86_64/entry.S). The first continuation updates the TSS, resets the panic trace boundary and checks the active root, registers, PAT and stack before printing `CHITOS-M5-VM-OK`.

| Region | Permissions | PAT entry |
| --- | --- | --- |
| Kernel text | Read, execute | 0, write-back |
| Kernel rodata | Read | 0 |
| Kernel requests, data and BSS | Read, write | 0 |
| Usable RAM, loader RAM and active stacks | Read, write | 0 |
| Direct aliases of the kernel, modules, ACPI and reserved-mapped firmware data | Read | 0 |
| Framebuffer | Read, write | 5, write-combining |
| [Explicit ACPI table views](notes/M7.md) | Read | 0, write-back |
| Explicit MMIO | Read, write | 3, uncached |

Only text is executable at normal boot. All kernel leaves are supervisor-only. Kernel image, direct map and stack leaves are global. Explicit ACPI views use non-global 4 KiB leaves. The HHDM retains the loader offset, normally `0xffff800000000000` in these guests. Usable RAM uses 2 MiB leaves where both addresses align and the whole leaf fits one usable range. Other leaves are 4 KiB. Holes and arbitrary device addresses have no implicit mapping. Firmware MTRRs can affect effective caching.

## Stacks

All four stacks grow toward lower addresses. Each starts above its own absent 4 KiB page. These are byte offsets from the start of the fixed window.

| Stack | Guard | First mapped byte | Top |
| --- | --- | --- | --- |
| Bootstrap, 64 KiB | 0 | `0x1000` | `0x11000` |
| Double fault, IST1 | `0x11000` | `0x12000` | `0x16000` |
| NMI, IST2 | `0x16000` | `0x17000` | `0x1b000` |
| Machine check, IST3 | `0x1b000` | `0x1c000` | `0x20000` |

The early IST arrays in BSS protect the handoff until the guarded stacks are mapped. The old loader stack and page tables stay reserved under the [boot retirement rules](boot-contract.md#boot-data-retired).

## API and ownership

- `vm_reserve` takes pages and a power-of-two alignment in bytes. It uses first fit with 256 static reservation records. Release exactly the original span after removing its mappings.
- `vm_map`, `vm_unmap` and `vm_protect` operate on complete 4 KiB or 2 MiB leaves. The caller owns the backing frames. Unmapping prunes empty intermediate tables. Failed walks roll back new tables. Changing an existing cache type requires a separate alias review and is rejected. Writable executable leaves and user access to the upper half are forbidden.
- `vm_translate` returns the physical byte address including the offset, leaf size and abstract flags. Virtual address zero is invalid. The upper and lower canonical ranges are disjoint.
- `map_mmio` takes a physical byte range, covers partial pages, preserves its offset and rejects overlap with RAM or the framebuffer. Drivers must first identify a valid device aperture. Pair with `unmap_mmio` using the same address and byte count.
- Only the bootstrap CPU mutates these structures, with interrupts disabled. INVLPG invalidates individual local translations. Toggling PGE flushes global translations too. Before M12 reuses a frame or table shared with another CPU it must serialize updates and wait for remote TLB shootdowns.

## References

[Limine protocol 877c2d4](https://github.com/Limine-Bootloader/limine-protocol/blob/877c2d4c50e170575f8b8e7fbf7b8fa89b1dc157/PROTOCOL.md) covers memory layout, caching and machine state. [Intel SDM revision 090](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf), volume 3A sections 5.5, 5.10.4 and 14.12, describes page walks, invalidation and PAT programming. Figure 5-12 and table 7-5 cover page-fault bits and double faults.
