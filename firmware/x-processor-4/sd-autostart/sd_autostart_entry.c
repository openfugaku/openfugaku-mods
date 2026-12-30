/*
 * Entry of the SD autostart stub. It runs in place from internal flash on
 * every core with the state the stage-one continuation expects: SVC mode,
 * interrupts masked, MMU and caches off, DDR initialized. Secondary cores and
 * every failure branch to the stock continuation, whose address is the second word of the
 * configuration at the start of the image. Success enters the image loaded at RAM 0 exactly as FFINIT does.
 */
__asm__(
	".syntax unified\n"
	".arm\n"
	".section .text.fm_entry,\"ax\",%progbits\n"
	".global fm_autostart_entry\n"
	"fm_autostart_entry:\n"
	"\tmrc p15, 0, r0, c0, c0, 5\n"
	"\tands r0, r0, #3\n"
	"\tbne fm_stock\n"
	"\tldr r0, =fm_image_load\n"
	"\tldr r1, =fm_run_address\n"
	"\tldr r2, =fm_image_size\n"
	"1:\tldr r3, [r0], #4\n"
	"\tstr r3, [r1], #4\n"
	"\tsubs r2, r2, #4\n"
	"\tbhi 1b\n"
	"\tdsb\n"
	"\tisb\n"
	"\tldr r5, =fm_image_load\n"
	"\tldr sp, [r5]\n"
	"\tldr r4, =fm_autostart_main\n"
	"\tblx r4\n"
	"\tcmp r0, #0\n"
	"\tbne fm_stock\n"
	"\tldr r5, =fm_image_load\n"
	"\tldr r6, [r5, #8]\n"
	"\tmov r1, #0\n"
	"\tdsb\n"
	"\tmcr p15, 0, r1, c7, c5, 0\n"
	"\tdsb\n"
	"\tisb\n"
	"\tbx r6\n"
	"fm_stock:\n"
	"\tldr r5, =fm_image_load\n"
	"\tldr pc, [r5, #4]\n"
	".ltorg\n"
);
