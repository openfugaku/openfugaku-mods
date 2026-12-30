/* lib/osd-image on the X-Processor 4 (X-T3): the body's interface replaces include/. There is no
 * object pool to queue images into, so x70_osd_image and its relatives do not exist here; painters
 * blend into the current frame (x70_osd_frame.h) and share the glyph-table helpers. */
#ifndef X70_OSD_IMAGE_H
#define X70_OSD_IMAGE_H

#include "x70mod_assets.h"
#include "x70_osd_frame.h"

/* Glyph-sheet text (x70mod_assets.h glyph tables): the glyph of ch, or 0. */
const struct x70mod_glyph *x70_osd_glyph(const struct x70mod_glyph *glyphs, unsigned int count, char ch);

/* Sum of the advances of the glyphs of text; characters without a glyph are skipped. */
int x70_osd_text_width(const struct x70mod_glyph *glyphs, unsigned int count, const char *text);

/* Tight rows of straight-alpha A,B,G,R pixels in the passive overlay pass.
 * Keep the source valid until the pass completes. */
static inline void FM_Osd_drawBitmap(int x, int y, const unsigned int *pixels,
                                     unsigned int width, unsigned int height)
{
    (void)x70_osd_blit_stock_order(x, y, pixels, width, height);
}

#endif
