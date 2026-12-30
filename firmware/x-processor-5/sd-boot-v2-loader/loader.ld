/* Linked at an arbitrary page: only PC-relative relocations, so it runs wherever the packager
 * places it in the SRAM extension window. */
ENTRY(sdb2_entry)
SECTIONS {
    .text 0x100000 : { KEEP(*(.text.entry)) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) }
    .bss : { *(.bss .bss.* COMMON) }
    /DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.eh_frame*) }
}
