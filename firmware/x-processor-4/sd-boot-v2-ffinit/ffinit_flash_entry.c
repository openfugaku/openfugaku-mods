/*
 * Entry and continuation of the FFINIT without stage one (ffinit_flash.c). The ROM enters the
 * first word of ffinit.bin in SVC mode with interrupts masked and the MMU and caches off; it
 * branches to the image above the stage-one copy and stack. Cores other than 0 wait there.
 * Core 0 keeps the ROM's r0, r1 and sp for stage one, prepares the stage-one copy, restores them
 * and enters it. A failed preparation parks the core (no stage one ran, so there is no stock to
 * boot). Stage one continues at ffinit_flash_continue with DDR set up: fm_autostart_main loads
 * ffboot.bin and the core enters it at RAM 0 as FFINIT does; if loading fails it continues where
 * stage one would have (stock, or the installed autostart).
 */
__asm__(
	".syntax unified\n"
	".arm\n"
	".section .text.ffinit_flash_vector,\"ax\",%progbits\n"
	".global ffinit_flash_vector\n"
	"ffinit_flash_vector:\n"
	"\tb ffinit_flash_entry\n"

	".section .text.ffinit_flash_entry,\"ax\",%progbits\n"
	".global ffinit_flash_entry\n"
	"ffinit_flash_entry:\n"
	"\tmrc p15, 0, r4, c0, c0, 5\n"
	"\tands r4, r4, #3\n"
	"\tbne ffinit_flash_park\n"
	"\tldr r4, =ffinit_flash_rom_registers\n"
	"\tstr r0, [r4]\n"
	"\tstr r1, [r4, #4]\n"
	"\tstr sp, [r4, #8]\n"
	"\tldr r4, =fm_config\n"
	"\tldr sp, [r4]\n"
	"\tbl ffinit_flash_prepare\n"
	"\tcmp r0, #0\n"
	"\tbne ffinit_flash_park\n"
	"\tldr r4, =ffinit_flash_rom_registers\n"
	"\tldr r0, [r4]\n"
	"\tldr r1, [r4, #4]\n"
	"\tldr sp, [r4, #8]\n"
	"\tmov r2, #0\n"
	"\tdsb\n"
	"\tmcr p15, 0, r2, c7, c5, 0\n"
	"\tdsb\n"
	"\tisb\n"
	"\tldr pc, =ffinit_flash_stage_one\n"

	".global ffinit_flash_continue\n"
	"ffinit_flash_continue:\n"
	"\tmrc p15, 0, r4, c0, c0, 5\n"
	"\tands r4, r4, #3\n"
	"\tbne ffinit_flash_park\n"
	"\tldr r4, =fm_config\n"
	"\tldr sp, [r4]\n"
	"\tbl fm_autostart_main\n"
	"\tldr r4, =ffinit_flash_loaded\n"
	"\tstr r0, [r4]\n"
	"\tcmp r0, #0\n"
	"\tbne ffinit_flash_fallback\n"
	"\tldr r4, =fm_config\n"
	"\tldr r6, [r4, #8]\n"
	"\tmov r1, #0\n"
	"\tdsb\n"
	"\tmcr p15, 0, r1, c7, c5, 0\n"
	"\tdsb\n"
	"\tisb\n"
	"\tbx r6\n"
	"ffinit_flash_fallback:\n"
	"\tldr r4, =ffinit_flash_original\n"
	"\tldr pc, [r4]\n"

	".global ffinit_flash_park\n"
	"ffinit_flash_park:\n"
	"\twfi\n"
	"\tb ffinit_flash_park\n"
	".ltorg\n"

	".section .data.ffinit_flash_rom,\"aw\",%progbits\n"
	".balign 4\n"
	".global ffinit_flash_rom_registers\n"
	"ffinit_flash_rom_registers:\n"
	"\t.word 0, 0, 0\n"
	".global ffinit_flash_loaded\n"
	"ffinit_flash_loaded:\n"
	"\t.word 0xffffffff\n"
);
