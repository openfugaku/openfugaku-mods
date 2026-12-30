#include "api.h"
#include "x70mod.h"
#include "media/metadata_tables.h"
#include "../../include/fm_jpeg_canvas.h"

/* JPEG quality/encoder profiles: metadata_get_quality (capture metadata and
 * playback descriptors) takes the profile whose exact width, height and
 * format match, and halts the camera when none does. Added aspects encode
 * crops of the stock 3:2 L/M/S frames, so a size without its own row uses
 * the smallest stock row of that format containing it: its encoder limits
 * cover at least as many pixels. A canvas the registered MATTE adapter
 * composed is larger than every stock row; it uses the 4896x3264 L row, whose
 * tables are sized per pixel and whose file reservation the composer widens.
 * Exact matches and the stock end-of-table result for the remaining sizes,
 * including desqueeze, are unchanged. */
unsigned char metadata_find_quality_profile_index(unsigned int width, unsigned int height, int format)
{
    unsigned int count = sizeof metadata_modes / sizeof *metadata_modes, end, index;
    unsigned int best = count, best_area = 0, l_row = count;
    for (end = 0; end < count && metadata_modes[end].width; ++end) {
        const struct metadata_mode *mode = &metadata_modes[end];
        if (mode->width == width && mode->height == height && mode->format == format) return mode->quality;
        if (mode->width == 4896 && mode->height == 3264 && mode->format == format) l_row = end;
    }
    if (l_row < count && FM_StillJpeg_matchesCanvas(width, height)) return metadata_modes[l_row].quality;
    for (index = 0; index < end; ++index) {
        const struct metadata_mode *mode = &metadata_modes[index];
        unsigned int area = (unsigned int)mode->width * mode->height;
        if (mode->format == format && mode->width >= width && mode->height >= height &&
            (unsigned int)mode->width * 2 == (unsigned int)mode->height * 3 && (!best_area || area < best_area)) {
            best = index;
            best_area = area;
        }
    }
    if (best < count) return metadata_modes[best].quality;
    /* Stock: the end-of-table row's value, or 0 past a full table. */
    return end < count ? metadata_modes[end].quality : 0;
}
FM_OVERRIDE(metadata_find_quality_profile_index);
