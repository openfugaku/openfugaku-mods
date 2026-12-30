/* EXR II stage-2 handoff area, in the stage-2 half of the frozen 256 KiB range
 * above stage 2's image, BSS and stack and below stage 3: the boot record, the
 * SD progress word (firmware/exr-processor/boot/sd_progress.h, 0x1d01ff40),
 * the cycle total and the boot timeline. Unsuffixed: assembly loads them. */
#ifndef FM_STAGE2_LAYOUT_H
#define FM_STAGE2_LAYOUT_H

#define FM_STAGE2_RECORD_BASE 0x1d01ff00
#define FM_BOOT_CYCLES_BASE 0x1d01ff80
#define FM_BOOT_TIMELINE_BASE 0x1d01ffa0

#endif
