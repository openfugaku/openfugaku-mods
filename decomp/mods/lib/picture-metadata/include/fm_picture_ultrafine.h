#ifndef FM_PICTURE_ULTRAFINE_H
#define FM_PICTURE_ULTRAFINE_H

#include <stdbool.h>

/* Name ULTRAFINE as the quality in the MakerNote of every still taken while
 * `taking` answers true. The callback runs on stock's capture task. */
void FM_PictureMetadata_tagUltrafine(bool (*taking)(void));
/* The picture playback decoded last carries that name. False where the body
 * does not read or write it. */
bool FM_PictureMetadata_ultrafineShown(void);

#endif
