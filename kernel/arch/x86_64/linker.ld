OUTPUT_FORMAT(elf64-x86-64)
ENTRY(kmain)
PHDRS {
    text PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    . = 0xffffffff80000000;
    __kernel_start = .;
    .text : {
        __text_start = .;
        *(.text .text.*)
        __text_end = .;
    } :text
    .rodata ALIGN(4096) : {
        __rodata_start = .;
        *(.rodata .rodata.*)
        . = ALIGN(8);
        __ktest_start = .;
        KEEP(*(.ktest))
        __ktest_end = .;
        __ksym_start = .;
        KEEP(*(.ksym))
        __ksym_end = .;
        __rodata_end = .;
    } :rodata
    .limine_requests ALIGN(4096) : {
        __data_start = .;
        KEEP(*(.requests.start))
        KEEP(*(.requests.body))
        KEEP(*(.requests.end))
    } :data
    .data : {
        *(.data .data.*)
        __data_end = .;
    } :data
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.* COMMON)
        __bss_end = .;
    } :data
    __kernel_end = ALIGN(4096);
    /* We retain DWARF and frame pointers, without runtime exception unwinding. */
    /DISCARD/ : { *(.comment .note.* .eh_frame .eh_frame_hdr) }
}
