/* Facts for the EXR II stage-3 boot program, shared by every body: the
 * firmware id comes from stage 2's handoff.
 *
 * Stage 2 loads this image at FM_STAGE3_BASE and calls it with a versioned
 * handoff. The program installs the release's boot patch, then returns so the
 * stock boot continues. The patch file is read into the patch buffer; its
 * resident part and boot-file directory go where the patch says, anywhere
 * clear of stage 2 and stage 3, which run from FM_STAGE3_LOADERS_BASE up to
 * the patch buffer. */
#ifndef FM_STAGE3_FACTS_H
#define FM_STAGE3_FACTS_H

#define FM_STAGE3_PATCH_PATH "/firmware.patch"

#define FM_STAGE3_BASE 0x1d020000u
#define FM_STAGE3_CAPACITY 0x20000u
#define FM_STAGE3_IMAGE_LIMIT 0x1e000u
#define FM_STAGE3_STACK_BYTES 0x2000u
/* Stage 2's load address (stage2_facts.h FM_STAGE2_BASE): it is still running. */
#define FM_STAGE3_LOADERS_BASE 0x1d000000u
#define FM_STAGE3_PATCH_BUFFER 0x1d040000u
#define FM_STAGE3_PATCH_BUFFER_CAPACITY 0x2e0000u
/* The patch file is staged on a sector boundary: FM_SDHost_read moves a
 * misaligned destination one sector at a time over PIO instead of SDMA. */
#define FM_STAGE3_PATCH_STAGE_ALIGNMENT 512u

/* SD0 host and the two divider settings the ROM uses. Board pad and
 * parent-clock setup has already run before stage 3 starts. */
#define FM_STAGE3_SD_BASE 0xfff50000u
#define FM_STAGE3_SD_INITIALIZATION_CLOCK 0x0440u
#define FM_STAGE3_SD_TRANSFER_CLOCK 0x0500u
#define FM_STAGE3_SD_POLL_LIMIT 100000u

#endif
