// Read-only PSF2 data, linked into the kernel without runtime filesystem access.
.section .rodata.font,"a",@progbits
.balign 8
.global font_start, font_end
font_start:
.incbin FONT_FILE
font_end:
