/* A body without an internal flash writer (XP5 until the NOR writer gate):
 * nothing is installed, a request to install or remove is refused without
 * touching flash, and no boot block's bytes are ever kept for a retry. */
#include "fm_nand_bootloader.h"

int FM_NandBootloader_installed(void) { return 0; }
int FM_NandBootloader_install(void) { return FM_NAND_REFUSED; }
int FM_NandBootloader_uninstall(void) { return FM_NAND_REFUSED; }
int FM_NandBootloader_unwritten(void) { return 0; }
int FM_NandBootloader_retry(void) { return FM_NAND_REFUSED; }
int FM_NandBootloader_giveUp(void) { return 0; }
