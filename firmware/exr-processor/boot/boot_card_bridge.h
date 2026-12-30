/* The SD card of a body whose slot sits behind a card bridge, for stages 2
 * and 3. */
#ifndef FM_BOOT_CARD_BRIDGE_H
#define FM_BOOT_CARD_BRIDGE_H

#include "x70_fatfs.h"

enum {
    FM_BootCardBridge_NONE = 0,   /* the body's SD card is on SD0 */
    FM_BootCardBridge_READY = 1,  /* device reads and writes the SD card */
};

/* Opens the SD card through the card bridge when the firmware's body has one,
 * which the FujiMod catalog says (card_bridges.generated.h). The bridge must
 * still run as the body's NAND bootloader left it. Returns a value above, or
 * the FM_CardBridge_ failure code. */
int FM_bootCardBridge_open(const char *firmware, struct x70_fatfs_block_device *device);

#endif
