#ifndef X70_OSD_RASTER_H
#define X70_OSD_RASTER_H
#include "x70_osd_image.h"

/* Generated images share stock's font raster workspace during its synchronous
 * image upload. The descriptor and data stay alive until the render completes.
 * The callback fills every source pixel; no pixel storage belongs to the caller.
 * UILIB render pass only; returns 1 submitted, 0 no pool object, -1 invalid.
 * Source size is bounded by the stock 0x4b000-byte raster workspace. */
struct x70_osd_raster {
    void (*draw)(unsigned int *pixels,unsigned int width,unsigned int height,const void *data);
    const void *data;
};
int x70_osd_raster_in_group(unsigned int group,int x,int y,const struct x70_osd_raster *raster,
                          unsigned int width,unsigned int height,
                          unsigned int drawn_width,unsigned int drawn_height);

#endif
