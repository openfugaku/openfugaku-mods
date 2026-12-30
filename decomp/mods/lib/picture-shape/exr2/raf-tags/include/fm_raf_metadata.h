#ifndef FM_RAF_METADATA_H
#define FM_RAF_METADATA_H

#include "fm_raf_records.h"

/* Transforms run after stock serialization, on the recording task. They may
 * append at most 32 bytes in total (aspect hint: 8, zoom hint: 24). */
struct FM_RafTransform {
    int (*apply)(unsigned char *tags, int size);
    struct FM_RafTransform *next;
};
void FM_PictureMetadata_registerRaf(struct FM_RafTransform *transform);
#endif
