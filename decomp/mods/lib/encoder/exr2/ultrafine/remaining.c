/* Charge the complete RAF-sized file ceiling in the native shot estimator. */
#include "api.h"
#include "x70mod.h"
#include "settings/system_properties.h"
#include "../../include/fm_still_jpeg_ultrafine.h"
#include "../../include/target/fm_ultrafine_port.h"

X70_SHARED unsigned int jpeg_remaining_extent;

int jpeg_counted_extent(int first, int second, unsigned int quality,
    unsigned int variant, unsigned int format, int alternate, int auxiliary_kind,
    const struct system_property_request *metadata, unsigned int layout)
{
    unsigned int unit;
    if (!FM_StillJpeg_ultrafineSelected())
        return dcfu_calculate_property_extent(first, second, quality, variant,
            format, alternate, auxiliary_kind, metadata, layout);
    /* JPEG-only and RAW+JPEG calls reach separate call sites. RAW+JPEG adds
     * its unchanged RAW extent after this JPEG extent. A file consumes whole
     * filesystem clusters even when its byte ceiling ends inside one. */
    unit = system_get_property9();
    if (!unit) return 0;
    jpeg_remaining_extent = ((JPEG_ULTRA_FINE_FILE_BYTES - 1) / unit + 1) * unit;
    return (int)jpeg_remaining_extent;
}
FM_HOOK_CALL(dcfu_calculate_record_capacity, dcfu_calculate_property_extent, 1, jpeg_counted_extent);
FM_HOOK_CALL(dcfu_calculate_record_capacity, dcfu_calculate_property_extent, 2, jpeg_counted_extent);
FM_HOOK_CALL(dcfu_calculate_record_capacity, dcfu_calculate_property_extent, 3, jpeg_counted_extent);
FM_HOOK_CALL(dcfu_calculate_record_capacity, dcfu_calculate_property_extent, 4, jpeg_counted_extent);
