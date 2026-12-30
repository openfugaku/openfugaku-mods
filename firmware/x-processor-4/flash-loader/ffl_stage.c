/*
 * Flash-loader stage: initialize the serial flash read-only, check the
 * installed firmware, copy the stock loader to RAM 0, apply mod words and
 * enter the loader. Any failure halts in a coded LED refusal; the stage
 * never enters a partially built loader and never touches flash or SD cards
 * for writing.
 */
#include "ffl_core.h"

/* The relocated header; the linker script (or the host test) defines it. */
extern const struct ffl_header ffl_header;

u32 ffl_crc_table[256];
u32 ffl_stage_failed_id;
u32 ffl_stage_error;

static void wait_cycles(u32 cycles)
{
	u32 start = ffl_hw_cycles();
	while (ffl_hw_cycles() - start < cycles)
		ffl_hw_spin_hint();
}

static FFL_NORETURN void fail(const struct ffl_header *h, int code)
{
	ffl_stage_error = (u32)code;
	if (!(h->flags & FFL_FLAG_LED))
		ffl_hw_halt();
	for (;;) {
		for (int i = 0; i < code; i++) {
			ffl_hw_write32(h->led_register, h->led_on);
			wait_cycles(h->led_half_period);
			ffl_hw_write32(h->led_register, h->led_off);
			wait_cycles(h->led_half_period);
		}
		wait_cycles(h->led_half_period);
		wait_cycles(h->led_half_period);
		wait_cycles(h->led_half_period);
		wait_cycles(h->led_half_period);
	}
}

static int loader_patch_in_range(const struct ffl_header *h, const struct ffl_word_patch *p, u32 i)
{
	const struct ffl_window *w = ffl_header_windows(h);
	for (u32 k = 0; k < h->window_count; k++)
		if (w[k].kind == FFL_WINDOW_LOADER_RAM && p[i].address >= w[k].low && p[i].address <= w[k].high
		    && 4 <= w[k].high - p[i].address)
			return 1;
	return 0;
}

void ffl_stage_main(void)
{
	const struct ffl_header *h = &ffl_header;
	int status;

	/* S0: entry-contract assumptions, then the LED clock and I-cache. A header
	 * that fails validation can still blink code 6 when it carries its magic
	 * and the LED flag, because FFINIT verified the file's CRC32. */
	int state_ok = ffl_hw_core_id() == 0 && (ffl_hw_cpsr() & 0x1fu) == 0x13u && (ffl_hw_sctlr() & 0x1005u) == 0;
	if (state_ok)
		state_ok = ffl_check_header(h) == FFL_OK;
	if (h->magic == FFL_HEADER_MAGIC && (h->flags & FFL_FLAG_LED) && h->led_half_period)
		ffl_hw_cycles_enable();
	if (!state_ok) {
		if (h->magic == FFL_HEADER_MAGIC && (h->flags & FFL_FLAG_LED) && h->led_half_period)
			fail(h, FFL_E_STATE);
		ffl_hw_halt();
	}
	ffl_hw_icache(1);

	ffl_crc32_table(ffl_crc_table);
	if (ffl_flash_initialize(&h->flash) != FFL_OK
	    && (!(h->flags & FFL_FLAG_CALIBRATE_ON_IDENTITY) || h->identity_count == 0
	        || ffl_flash_calibrate_identity(&h->flash, ffl_crc_table, ffl_header_identity(h)) != FFL_OK))
		fail(h, FFL_E_FLASH_SAMPLE);
	if (ffl_flash_identity(&h->flash, ffl_crc_table, ffl_header_identity(h), h->identity_count,
	                       &ffl_stage_failed_id) != FFL_OK)
		fail(h, FFL_E_IDENTITY);
	if (h->flags & FFL_FLAG_APPLY_MODS)
		if ((status = ffl_install_regions(h)) != FFL_OK)
			fail(h, status);
	if ((status = ffl_loader_copy(h, ffl_crc_table)) != FFL_OK)
		fail(h, status);

	const struct ffl_word_patch *patches = ffl_header_loader_patches(h);
	for (u32 i = 0; i < h->loader_patch_count; i++)
		if (!loader_patch_in_range(h, patches, i))
			fail(h, FFL_E_LOADER_WORD);
	struct ffl_patch_result r = ffl_apply_words(patches, h->loader_patch_count);
	if (r.applied != h->loader_patch_count)
		fail(h, FFL_E_LOADER_WORD);

	ffl_hw_barrier();
	ffl_hw_icache(0);
	ffl_hw_enter_ram0();
}
