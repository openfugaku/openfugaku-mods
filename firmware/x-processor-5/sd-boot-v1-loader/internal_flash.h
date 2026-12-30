#ifndef XP5_INTERNAL_FLASH_H
#define XP5_INTERNAL_FLASH_H
#include <stdint.h>

/* Binding of the internal-flash build (-DXP5_INTERNAL_FLASH): the card supplies the RAM image
 * alone and the installed flash stays attached. The packager fills the inputs; the loader
 * writes the last three words (the status of the fallback). */
struct setup_sd_internal_flash {
    uint64_t abi;
    /* 0: a failed load halts. 1: it waits, restores the stock reset image and continues from
     * the installed flash. */
    uint64_t fallback;
    uint64_t wait_seconds;
    /* Flash aperture address and size (a multiple of 8) of the stock reset image, and its
     * CRC-32 (the packager measured it in the update the startup is built from). */
    uint64_t restore_source, restore_bytes, restore_crc32;
    /* Interrupt frames (SGI_base) of cores 1 to 3, held during the load. Each is checked to be
     * the redistributor of its core before it is written. */
    uint64_t secondary_sgi[3];
    /* Outputs: one of the FLASH_* values, the CRC-32 the loader measured over the aperture
     * before it gated RAM 0, and the one over the entry it is about to restore and RAM [16, restore_bytes). */
    uint64_t status, aperture_crc32, ram_crc32;
};
enum {
    FLASH_FALLBACK_UNSET = 0,     /* no fallback requested, or not reached yet */
    FLASH_FALLBACK_ARMED = 1,     /* the aperture held the stock reset image */
    FLASH_FALLBACK_OFF = 2,       /* it did not: a failed load halts */
    FLASH_RESTORED = 3,           /* a fallback restored RAM 0 and the read-back matched */
    FLASH_RESTORE_MISMATCH = 4,   /* the read-back differed: halted with -106 */
};
extern volatile struct setup_sd_internal_flash setup_sd_internal_flash;
#endif
