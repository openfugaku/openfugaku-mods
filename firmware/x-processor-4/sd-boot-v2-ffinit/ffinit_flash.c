/*
 * FFINIT that carries no stage one: it has the boot ROM load the camera's own stage one from
 * internal flash, as a normal power-on does, and takes over where stage one continues.
 *
 * The ROM's button-chord SD boot loads ffinit.bin to SRAM and enters its first word without
 * touching serial flash. ffinit_flash_prepare then calls the ROM's serial-flash boot routine
 * (what the ROM runs at a normal power-on): it sets up the flash controller, copies block 0's
 * header, applies its register operations and copies stage one's code to the start of SRAM.
 * The continuation literal in that copy (normally the stock continuation in flash, or the SD
 * autostart stub when installed) is pointed at ffinit_flash_continue instead, and the entry code
 * enters stage one with the registers the ROM hands it. Stage one sets up DDR and continues here;
 * fm_autostart_main (../sd-autostart/sd_autostart.c) then loads and checks ffboot.bin.
 */
typedef unsigned int u32;

struct ffinit_flash_config {
	u32 rom_load_serial_flash;   /* the ROM's serial-flash boot routine: int (u32 mode) */
	u32 flash_mode;              /* its mode at a normal power-on */
	u32 return_code;             /* SRAM address of stage one's `ldr lr, [pc, #0x60]; bx lr` */
	u32 literal;                 /* SRAM address of the literal it loads */
	u32 stock_continuation;      /* the literal in stock flash */
	u32 autostart_continuation;  /* the literal with the SD autostart installed */
};

const volatile struct ffinit_flash_config ffinit_flash_config
	__attribute__((section(".ffinit_flash_config"), used)) = {0};

/* Where stage one would have continued; the entry code continues there when loading fails. */
volatile u32 ffinit_flash_original __attribute__((section(".data")));
volatile u32 ffinit_flash_status __attribute__((section(".data")));

extern char ffinit_flash_continue[];

#define LDR_LR_PC_60 0xe59fe060u
#define BX_LR 0xe12fff1eu

int ffinit_flash_prepare(void)
{
	volatile u32 *code, *literal;
	u32 old;
	if (((int (*)(u32))ffinit_flash_config.rom_load_serial_flash)(ffinit_flash_config.flash_mode))
		return ffinit_flash_status = 1;
	code = (volatile u32 *)ffinit_flash_config.return_code;
	literal = (volatile u32 *)ffinit_flash_config.literal;
	if (code[0] != LDR_LR_PC_60 || code[1] != BX_LR)
		return ffinit_flash_status = 2;
	old = *literal;
	if (old != ffinit_flash_config.stock_continuation && old != ffinit_flash_config.autostart_continuation)
		return ffinit_flash_status = 3;
	ffinit_flash_original = old;
	*literal = (u32)ffinit_flash_continue;
	return ffinit_flash_status = 0;
}
