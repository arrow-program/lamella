OUTPUT_FORMAT(pei-x86-64)
SECTIONS {
    . = 0xffffffff80100000;
    .text  : { *(.text.entry) *(.text*) }
    .rdata : { *(.rdata*) }
    .data  : { *(.data*) }
    .bss   : { bss_start = .; *(.bss*) *(COMMON) . = ALIGN(16); bss_end = .; }
    /DISCARD/ : { *(.pdata*) *(.xdata*) *(.comment*) *(.eh_frame*) *(.reloc*) }
}
