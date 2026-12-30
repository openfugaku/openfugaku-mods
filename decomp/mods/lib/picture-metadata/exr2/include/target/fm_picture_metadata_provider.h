#ifndef FM_PICTURE_METADATA_PROVIDER_H
#define FM_PICTURE_METADATA_PROVIDER_H

#include "fm_picture_metadata_plan.h"

struct exif_parser;

/* The retained X70 adapter supplies legacy values and synchronous readers. */
typedef bool (*FM_PictureLegacyValues)(const void *source, FM_PictureValues *values);
typedef void (*FM_PictureLegacyReader)(unsigned char *directory, unsigned char *tiff,
                                       struct exif_parser *parser, int size);
void FM_PictureMetadata_bindLegacy(FM_PictureLegacyValues values, FM_PictureLegacyReader reader);

/* The still provider supplies the settings it has already latched for the
 * owning pass. Its output binds the completed snapshot to the MakerNote source. */
void FM_PictureMetadata_latch(FM_PictureValues *snapshot, uint32_t owner, const void *settings);
void FM_PictureMetadata_bindOutput(const void *source, const FM_PictureValues *snapshot);
void FM_PictureMetadata_retireOutput(const void *source, const FM_PictureValues *snapshot);
void FM_PictureMetadata_expectSelection(uint32_t token);
void FM_PictureMetadata_refuseSelection(uint32_t token);
void FM_PictureMetadata_invalidateSource(void);
void FM_PictureMetadata_onSourceInvalidated(void (*callback)(uint32_t revision));
uint32_t FM_PictureMetadata_sourceRevision(void);

#endif
