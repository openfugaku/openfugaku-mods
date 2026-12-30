/* The body's memory for a staged SD card bundle (lib/xe5-staged-bundle):
 * the address and capacity of the stage request in the SD card's
 * FUJIMOD.BIN (the target's sd_boot_staged_bundle and _bytes), and the
 * words where bundles read the resident loader's outcome
 * (card_loader_status, lib/stock-diagnostics). */
#ifndef FM_XP5_STAGED_PLACE_H
#define FM_XP5_STAGED_PLACE_H

#include <stdint.h>

typedef struct {
    uintptr_t bundle;
    uint32_t bundle_bytes;
    uintptr_t report;
} FM_Xp5StagedPlace;

extern const FM_Xp5StagedPlace FM_Xp5Staged_place;

#endif
