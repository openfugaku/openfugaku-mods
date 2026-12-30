/* Processor facts for the EXR II stage-2 program.
 *
 * The bootloader loads this file at 0x1d000000 and calls its first byte. The
 * stage-2 half of the frozen 256 KiB range holds the image, its BSS and its
 * stack. The other half is the stage-3 load area. One word below the stage-3
 * area carries the chain handoff from the relocated copy stub.
 *
 * One FM_EXR2.BIN serves every EXR II body: it takes the firmware id from the
 * bootloader's r0, or identifies NAND when r0 is zero. Everything else here is
 * a processor fact, identical on every body. `tools/bringup` checks each value
 * against the catalog documents of all registered EXR II firmwares before the
 * image is built. */
#ifndef FM_STAGE2_FACTS_H
#define FM_STAGE2_FACTS_H

#define FM_STAGE2_FILE "FM_EXR2.BIN"
#define FM_STAGE2_NEW "FM_EXR2.NEW"
#define FM_STAGE3_STORE_PATH "/boot/fujimod.bin"

#define FM_STAGE2_BASE 0x1d000000u
#define FM_STAGE2_CAPACITY 0x20000u
#define FM_STAGE2_IMAGE_LIMIT 0x1f000u
#define FM_STAGE3_BASE 0x1d020000u
#define FM_STAGE3_CAPACITY 0x20000u
#define FM_STAGE2_CHAIN_SOURCE FM_STAGE3_BASE
#define FM_STAGE2_CHAIN_CAPACITY 0x1f000u
#define FM_STAGE2_STUB_BASE 0x1d03f000u
#define FM_STAGE2_STUB_CAPACITY 0x1000u
#define FM_STAGE2_CONTROL_BASE 0x1d03ff00u

/* The NAND bootloader lives in stage 1's 4 KiB code space, the first erased
 * run of that size in the first loaded block. A chain entry is accepted only
 * when the saved return address is inside it. */
#define FM_STAGE2_BOOTLOADER_LOW 0x100u
#define FM_STAGE2_BOOTLOADER_HIGH 0x1100u

/* SD0 host and the two divider settings the ROM uses for identification and
 * transfer. Board pad and parent-clock setup has already run in the ROM. */
#define FM_STAGE2_SD_BASE 0xfff50000u
#define FM_STAGE2_SD_INITIALIZATION_CLOCK 0x0440u
#define FM_STAGE2_SD_TRANSFER_CLOCK 0x0500u
#define FM_STAGE2_SD_POLL_LIMIT 100000u

#endif
