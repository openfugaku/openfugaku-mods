/* Flash-loader stage. ffl_run_address is supplied as a link symbol by the builder. */
ENTRY(ffl_entry)
EXTERN(ffl_stage_main)
SECTIONS
{
	.entry 0 : {
		KEEP(*(.text.ffl_vectors))
		. = 0x20;
		KEEP(*(.text.ffl_entry))
	}
	/DISCARD/ : { *(.text.ffl_hooks) *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) }
	ffl_header = ffl_run_address;
	.image (ffl_run_address + 0x100) : AT(0x200) {
		*(.text .text.*)
		*(.rodata .rodata.*)
		*(.data .data.*)
		. = ALIGN(32);
	}
	.bss (ffl_run_address + 0x8000) (NOLOAD) : {
		*(.bss .bss.*)
		*(COMMON)
	}
	ffl_stage_end = .;
	.got : { *(.got*) *(.igot*) }
	ASSERT(SIZEOF(.entry) <= 0x100, "ffl entry code exceeds 0x100 bytes")
	ASSERT(SIZEOF(.image) <= 0x7000, "ffl stage image too large")
	ASSERT(ffl_stage_end <= ffl_run_address + 0xf000, "ffl stage bss reaches the stack")
	ASSERT(SIZEOF(.got) == 0, "ffl stage must not use a GOT")
}
