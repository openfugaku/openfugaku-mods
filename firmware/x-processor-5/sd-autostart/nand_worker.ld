ENTRY(nand_worker_entry)
SECTIONS
{
	. = 0x00200000;
	.text : {
		KEEP(*(.text.entry))
		*(.text .text.*)
		*(.rodata .rodata.*)
		*(.data .data.*)
		. = ALIGN(8);
	}
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.bss .bss.*) *(COMMON) }
	.got : { *(.got*) *(.igot*) }
	ASSERT(SIZEOF(.got) == 0, "nand_worker must not use GOT")
	ASSERT(SIZEOF(.text) <= 0x1000, "nand_worker exceeds 4 KiB")
}
