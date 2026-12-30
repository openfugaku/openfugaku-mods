/*
 * FFINIT without stage one. The ROM loads ffinit.bin at ffinit_flash_load (the start of SRAM)
 * and enters its first word; stage one's copy later overwrites the start of SRAM up to its
 * stack, so the image runs from ffinit_flash_run, at the same offset in the file. The
 * ffinit_config words the SD autostart stub reads sit at ffinit_flash_config_offset.
 */
ENTRY(ffinit_flash_vector)
SECTIONS
{
	.vector ffinit_flash_load : {
		KEEP(*(.text.ffinit_flash_vector))
	}
	.image ffinit_flash_run : {
		KEEP(*(.text.ffinit_flash_entry))
		KEEP(*(.fm_config))
		KEEP(*(.ffinit_flash_config))
		*(.text .text.*)
		*(.rodata .rodata.*)
		*(.data .data.*)
		. = ALIGN(4);
	}
	ffinit_flash_image_end = .;
	/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) }
	.bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) }
	.got : { *(.got*) *(.igot*) }
	ASSERT(SIZEOF(.got) == 0, "FFINIT must not use a GOT")
	ASSERT(SIZEOF(.bss) == 0, "FFINIT must not use BSS: the ROM loads only the file")
	ASSERT(ffinit_flash_image_end <= ffinit_flash_load + ffinit_flash_config_offset,
	       "FFINIT image reaches the ffinit_config words")
}
