/*
 * SD autostart stub. The entry code runs in place from internal flash at
 * fm_flash_address. It copies the image to SRAM at fm_run_address and runs
 * it there, so the CRC32 loop does not fetch from flash.
 */
ENTRY(fm_autostart_entry)
SECTIONS
{
	.entry fm_flash_address : {
		KEEP(*(.text.fm_entry))
	}
	.image fm_run_address : AT(fm_flash_address + SIZEOF(.entry)) {
		KEEP(*(.fm_config))
		*(.text .text.*)
		*(.rodata .rodata.*)
		*(.data .data.*)
		. = ALIGN(4);
	}
	fm_image_load = LOADADDR(.image);
	fm_image_size = SIZEOF(.image);
	/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) *(.bss .bss.*) *(COMMON) }
	.got : { *(.got*) *(.igot*) }
	ASSERT(SIZEOF(.got) == 0, "stub must not use a GOT")
	ASSERT(SIZEOF(.entry) <= 0xc0, "stub entry code exceeds 0xc0 bytes")
	ASSERT(SIZEOF(.entry) + SIZEOF(.image) <= fm_max_size, "stub exceeds its flash budget")
}
