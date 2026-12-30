#ifndef FM_NAND_BOOTLOADER_H
#define FM_NAND_BOOTLOADER_H

#include "fm_nand_backup.h"

int FM_NandBootloader_installed(void);
int FM_NandBootloader_install(void);
int FM_NandBootloader_uninstall(void);
int FM_NandBootloader_unwritten(void);
int FM_NandBootloader_retry(void);
int FM_NandBootloader_giveUp(void);

#endif
