#ifndef FM_PICTURE_METADATA_RAF_H
#define FM_PICTURE_METADATA_RAF_H

#include "include/fm_picture_metadata_plan.h"

typedef struct {
    uint16_t id, size;
    const uint8_t *bytes;
    bool replace;
} FM_PictureRafEdit;

/* Edits have distinct IDs. Replacements must match the existing extent.
 * The buffer and length are unchanged on refusal. */
bool FM_PictureMetadata_editRaf(uint8_t *records, size_t *size, size_t capacity,
                                const FM_PictureRafEdit *edits, unsigned count);

#endif
