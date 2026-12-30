#ifndef FM_PIXEL_SHIFT_MEMORY_H
#define FM_PIXEL_SHIFT_MEMORY_H

#include <stdint.h>

/* What the parts that merge pixel-shift frames in the camera need of its
 * memory (lib/pixel-shift-probe, lib/pixel-shift-merge), and the small text
 * builder and reader of their files. Addresses are the processor's own. */
/* 1 while stock has all four memory banks powered and mapped. */
uint32_t FM_PixelShiftMemory_banksOn(void);
/* Every page of the range is mapped for a load, or with `write` for a store (lib/memory-map); nothing is loaded. */
uint32_t FM_PixelShiftMemory_span(uint64_t address, uint64_t bytes, uint32_t write);
/* Stock's own switch of a page range between cached and uncached, as its
 * raw stages use it: 1 cached, 0 uncached (cleaned first). 0 when done. */
int FM_PixelShiftMemory_cached(uint64_t address, uint64_t bytes, uint32_t on);
/* Stock's cache clean of a range (written back and dropped from the cache), for memory that is mapped cached
 * and that hardware reads next. */
void FM_PixelShiftMemory_clean(uint64_t address, uint64_t bytes);
/* The processor's counter. */
uint64_t FM_PixelShiftMemory_counter(void);
/* The running core's pace: `steps` steps of a multiply chain in registers (three instructions, no memory; a
 * step is as many of the core's clock cycles as its multiplier is deep), in the counter's ticks. */
uint32_t FM_PixelShiftMemory_pace(uint32_t steps);
/* The running core's cycle counter, started where it stands when it does not count (the two registers stock's
 * own start writes; nothing is reset or stopped, so a stock measurement going on is not disturbed, and one that
 * starts or stops meanwhile shows as a count that does not fit).  `control` gets PMCR_EL0 as it was found. */
uint64_t FM_PixelShiftMemory_cycles(uint32_t *control);
/* Text into a buffer of `size` bytes at `*used`, never past it. */
void FM_PixelShiftMemory_text(char *buffer, uint32_t size, uint32_t *used, const char *text);
void FM_PixelShiftMemory_hex(char *buffer, uint32_t size, uint32_t *used, uint64_t value);
void FM_PixelShiftMemory_number(char *buffer, uint32_t size, uint32_t *used, uint64_t value);
/* "NAME=" and the hexadecimal number after it in `text`; 0 when absent. */
uint32_t FM_PixelShiftMemory_value(const char *text, const char *name, uint64_t *value);

/* Memory beside the mod image for the big buffers of pixel shift, so that they take no room in the load
 * window beside the other mods (xp5/staged.c). It is the staging memory of the SD boot v2 loader: the copy of
 * the bundle file it reads before the firmware starts, which nothing reads once the bundle is installed
 * (tools/sd_boot/xe5_card_loader/README.md: the firmware does not know that memory). The parts lie at fixed
 * places right below the staging's top 256 KiB, which stay free for the X-E5's Wi-Fi agent (still to come: pull
 * request 5073), from the target's sd_boot_staged_pixel_shift on; the agent's uploads end there. A part is handed
 * out only when every page is mapped for writing at its own address as the same kind of memory as the mod image,
 * cached the same way (lib/memory-map); it is
 * zeroed when first taken, as the static buffers it replaces were. 0: not available (the caller does without it, as
 * when its own check of that memory fails). */
enum {
    FM_PIXEL_SHIFT_MEMORY_DSP = 0,         /* lib/dsp-jobs/xp5: the DSP program's copy and the row buffers */
    FM_PIXEL_SHIFT_MEMORY_CALIBRATION = 1, /* lib/pixel-shift-options/xp5 incal.c: the measurement's context */
    FM_PIXEL_SHIFT_MEMORY_WORKERS = 2,     /* lib/pixel-shift-160/xp5: the stacks of the merge's three worker tasks */
    FM_PIXEL_SHIFT_MEMORY_PARTS = 3,
};
#define FM_PIXEL_SHIFT_MEMORY_DSP_BYTES 0xcc000u
#define FM_PIXEL_SHIFT_MEMORY_CALIBRATION_BYTES 0x100000u
#define FM_PIXEL_SHIFT_MEMORY_WORKERS_BYTES 0x30000u
void *FM_PixelShiftMemory_part(uint32_t part);
/* A part's state (0 not asked for yet, 1 handed out, 2 refused) and a sum over its words as they are now (0 when
 * a page is not mapped): a part nobody of ours writes must keep its sum, or somebody else uses that memory. */
uint32_t FM_PixelShiftMemory_partState(uint32_t part);
uint64_t FM_PixelShiftMemory_partSum(uint32_t part);

#endif
