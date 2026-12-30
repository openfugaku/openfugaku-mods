#ifndef FM_PICTURE_METADATA_H
#define FM_PICTURE_METADATA_H

#include "fm_picture_metadata_plan.h"

/* Build-time records are read from the selected objects before linking. The
 * callback is evaluated when development is latched, never by the writer. */
#define FM_PICTURE_TAG(name, tag, kind, format_version, output_value) \
    static bool fm_picture_hidden_##name(void) { return FM_FEATURE_HIDDEN(); } \
    static const FM_PictureTag fm_picture_tag_##name \
        __attribute__((used, aligned(4), section("fm_picture_tags"))) = { \
            FM_FEATURE_KEY, (tag), FM_PICTURE_##kind, (format_version), (output_value), \
            fm_picture_hidden_##name, \
        }

/* The provider presents a copy to the session initializer. A rejected or
 * invalidated revision has no values. */
void FM_PictureMetadata_selected(FM_PictureSource *source);
FM_PictureValue FM_PictureMetadata_sourceValue(const FM_PictureSource *source, uint16_t id);

#endif
