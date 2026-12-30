/* Stock's IMAGE SIZE table, read as stock reads it, including its 16:9 rounding. */
#include "../include/target/fm_picture_aspect_provider.h"
#include "api.h"
#include "settings/setting_value_tables.h"
#include <stdint.h>

bool FM_PictureShape_stockDimensions(unsigned int size, struct FM_PictureAspect aspect,
                                     unsigned int *width, unsigned int *height)
{
    const unsigned int native = FM_PictureAspect_native(aspect);
    if (size > 2 || (native == FM_CAMERA_ASPECT_3_2 && !FM_PictureAspect_equal(aspect, 3, 2))) return false;
    *width = conversion_lookup_value(size, native);
    *height = conversion_lookup_alternate_value(size, native);
    return true;
}
