#ifndef FM_XPP_RELEASE_CARD_H
#define FM_XPP_RELEASE_CARD_H

#include "x70_ota_store.h"
#include "fm_boot_patch.h"

/* Take over the SD card selected by Agate ROM, record the attempt and
 * read the selected release's patch into staging. The ROM file API must
 * finish before this call. A successful plan with gen < 0 means no release.
 * Length is published only after a full read and successful file close.
 * CRC carries the contiguous prefix read directly into staging by the driver.
 * Finish every call with xpp_release_card_close to unmount the volume. */
int xpp_release_card_read_patch(const char *firmware, void *staging,
                                uint32_t capacity, uint32_t *length,
                                struct x70_ota_boot_plan *plan, struct fm_boot_patch_crc *crc,
                                uint32_t variant);

/* Record refusal for this attempt if its state can still be read and written.
 * Pass NULL on success or if there was no selected release. */
void xpp_release_card_close(const struct x70_ota_boot_plan *plan, const char *error);

#endif
