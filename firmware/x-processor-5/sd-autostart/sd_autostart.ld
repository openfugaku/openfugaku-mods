/*
 * X-Processor 5 SD autostart stub linker script.
 *
 * .entry runs in place from internal serial NOR Sector 2 (fm_flash_address,
 * 0xf0040000). On core 0 it copies .image to boot SRAM (fm_run_address,
 * 0xff81c000) so the CRC32 and SD load execute from SRAM, then hands off to
 * DRAM 0 (stock reset stage).
 */
ENTRY(fm_autostart_entry)
SECTIONS
{
	.entry fm_flash_address : {
		KEEP(*(.text.fm_entry))
		KEEP(*(.text.fm_probe))
		. = ALIGN(8);
	}
	.image fm_run_address : AT(fm_flash_address + SIZEOF(.entry)) {
		KEEP(*(.fm_config))
		*(.text .text.*)
		*(.rodata .rodata.*)
		*(.data .data.*)
		. = ALIGN(8);
	}
	fm_image_load = LOADADDR(.image);
	fm_image_size = SIZEOF(.image);
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.bss .bss.*) *(COMMON) }
	.got : { *(.got*) *(.igot*) }
	ASSERT(SIZEOF(.got) == 0, "stub must not use a GOT")
	ASSERT(SIZEOF(.entry) <= fm_entry_max, "stub entry code exceeds budget")
	ASSERT(SIZEOF(.entry) + SIZEOF(.image) <= fm_max_size, "stub exceeds its flash budget")
}
