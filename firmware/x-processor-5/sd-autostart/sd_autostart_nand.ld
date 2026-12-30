/*
 * Linker script for X-M5 1.30 single-unit Serial-NAND autostart stub.
 *
 * .entry sits at fm_flash_address (0x186b0 in DRAM reset-stage tail).
 * .image executes from boot SRAM (fm_run_address = 0xff832200). The Python
 * builder splits .image into Part 1 (0x186b0 + SIZEOF(.entry) .. 0x19000) and
 * Part 2 (0x001c8 .. 0x001c8 + part2_size) inside reset-stage.bin, and
 * patches fm_part1_size / fm_part2_size via symbols passed to ld.lld.
 */
ENTRY(fm_autostart_entry)
SECTIONS
{
	.entry fm_flash_address : {
		KEEP(*(.text.fm_entry))
		. = ALIGN(8);
	}
	.image fm_run_address : {
		KEEP(*(.fm_config))
		KEEP(*(.text.fm_sram_trampoline))
		*(.text .text.*)
		*(.rodata .rodata.*)
		*(.data .data.*)
		. = ALIGN(8);
	}
	fm_entry_size = SIZEOF(.entry);
	fm_image_size = SIZEOF(.image);
	fm_part1_load = fm_flash_address + SIZEOF(.entry);
	fm_part1_cap = 0x19000 - fm_part1_load;
	fm_part1_size = (fm_image_size <= fm_part1_cap) ? fm_image_size : fm_part1_cap;
	fm_part2_load = 0x001c8;
	fm_part2_size = (fm_image_size <= fm_part1_cap) ? 0 : (fm_image_size - fm_part1_cap);
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.bss .bss.*) *(COMMON) }
	.got : { *(.got*) *(.igot*) }
	ASSERT(SIZEOF(.got) == 0, "stub must not use a GOT")
	ASSERT(SIZEOF(.entry) <= 0x100, "entry exceeds 0x100 bytes")
	ASSERT(fm_part2_size <= (0x00800 - 0x001c8), "part2 exceeds reset-stage NOP padding 0x1c8..0x800")
}
