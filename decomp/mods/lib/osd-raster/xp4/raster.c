/* lib/osd-raster on the X-Processor 4 (X-T3): see README.md. Each descriptor is decoded into one
 * small scratch buffer at draw time and blended straight into the current frame
 * (lib/osd-image x70_osd_frame.h). Nothing is retained: the RLE data is the only resident copy
 * of an image, and the mod region pays for the scratch alone. Integer arithmetic only.
 * Descriptors carry the stock OSD pixel order (bytes A,B,G,R: alpha in the low byte), which is
 * also the frame's order; the blend skips transparent pixels and stores opaque ones as they are. */
#include "x70mod.h"
#include "x70_osd_frame.h"
#include "x70_osd_raster.h"

#define SCRATCH_WORDS 3136u    /* 12.25 KiB: the largest source image, in pixels (FujiMod brand: 110x28) */

/* Named for tests; touched by the painter pass alone, which runs on one task. Scratch: each draw
 * fills it before reading it, so a retained bulk region may take it (the X-T3's). */
unsigned int x70_osd_raster_scratch[SCRATCH_WORDS] X70_DATA_REGION_LATE(osd_raster_scratch);

int x70_osd_raster_in_group(unsigned int group, int x, int y, const struct x70_osd_raster *raster,
                            unsigned int width, unsigned int height, unsigned int drawn_width,
                            unsigned int drawn_height)
{
    (void)group;    /* draw groups order stock objects; a frame blend has a single layer */
    if (!raster || !raster->draw || !width || !height || width > SCRATCH_WORDS / height ||
        drawn_width != width || drawn_height != height)
        return -1;
    if (!x70_osd_frame_active())
        return 0;
    if (x >= (int)x70_osd_frame_width() || y >= (int)x70_osd_frame_height() ||
        x + (int)width <= 0 || y + (int)height <= 0)
        return 0;
    raster->draw(x70_osd_raster_scratch, width, height, raster->data);
    return x70_osd_blit_stock_order(x, y, x70_osd_raster_scratch, width, height) ? 1 : 0;
}
