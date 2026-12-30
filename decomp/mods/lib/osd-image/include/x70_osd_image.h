/* lib/osd-image: kind-2 OSD image objects queued during the stock overlay
 * render pass (README.md). Call only from that pass (overlay render task):
 * objects come from the layer-1 pool that each render rebuilds.
 * Coordinates are 720x480 LCD pixels; HDMI output doubles them in stock. */
#ifndef X70_OSD_IMAGE_H
#define X70_OSD_IMAGE_H

#include "x70mod_assets.h"

/* One image: pixels are 32-bit A,B,G,R, stride in pixels (0 = every row
 * repeats the first). Nothing is queued for null pixels, an empty size or an
 * exhausted object pool. */
void x70_osd_image(int x, int y, const void *pixels, unsigned int width, unsigned int height,
                   unsigned int stride);

/* Explicit SDK draw group (0..19); allocation stays in the normal bank-1 pool.
 * Returns the queued object, or NULL when nothing was queued. */
struct ov48b_resource_object;
struct ov48b_resource_object *x70_osd_image_in_group(unsigned int group,int x,int y,const void *pixels,unsigned int width,
                           unsigned int height,unsigned int stride,unsigned int drawn_width,unsigned int drawn_height);

/* Source dimensions and display dimensions are independent. */
void x70_osd_image_scaled(int x,int y,const void *pixels,unsigned int width,unsigned int height,
                         unsigned int stride,unsigned int drawn_width,unsigned int drawn_height);

/* An asset at its natural size, or its rows stretched to width x height
 * (0 = natural). */
void x70_osd_asset(int x, int y, const struct x70mod_image *image, unsigned int width, unsigned int height);

/* Per-draw image destination used by the shared asset and glyph helpers. */
struct x70_osd_painter {
    void (*image)(void *context, int x, int y, const void *pixels,
                  unsigned int width, unsigned int height, unsigned int stride);
    void *context;
};

/* Painter-aware versions of the shared helpers. A null painter or image
 * callback draws nothing. */
void x70_osd_paint_asset(const struct x70_osd_painter *painter, int x, int y,
                         const struct x70mod_image *image, unsigned int width, unsigned int height);

/* count A,B,G,R pixels of one color (0xRRGGBB) from one coverage byte each
 * (modassets "coverage" images: lz4, packed bytes), for a sheet the caller
 * keeps only while it draws. 0, or nonzero for coverage that does not unpack
 * to count bytes. */
int x70_osd_tint(unsigned char *pixels, const unsigned char *packed, unsigned int packed_bytes, unsigned int count,
                 unsigned int rgb);

/* Glyph-sheet text (x70mod_assets.h glyph tables): the glyph of ch, or 0. */
const struct x70mod_glyph *x70_osd_glyph(const struct x70mod_glyph *glyphs, unsigned int count, char ch);

/* Sum of the advances of the glyphs of text; characters without a glyph
 * are skipped, as x70_osd_text skips them. */
int x70_osd_text_width(const struct x70mod_glyph *glyphs, unsigned int count, const char *text);

/* Draws text left-aligned with its sheet top at (x, y). */
void x70_osd_text(int x, int y, const struct x70mod_image *sheet, const struct x70mod_glyph *glyphs,
                  unsigned int count, const char *text);

/* Draw glyph images through painter, preserving the sheet offsets and stride. */
void x70_osd_paint_text(const struct x70_osd_painter *painter, int x, int y,
                        const struct x70mod_image *sheet, const struct x70mod_glyph *glyphs,
                        unsigned int count, const char *text);

/* Expand coverage to straight A,B,G,R pixels using a 0xRRGGBB ink.
 * The caller owns four destination bytes per pixel through the last draw. */
void FM_Osd_tintCoverage(unsigned char *pixels, const unsigned char *coverage,
                         unsigned int count, unsigned int rgb);

/* 1 when the stock code at function can run now: resident code, or a streamed
 * code overlay that has finished loading. Code outside the render pass (timer
 * callbacks, other tasks) checks every overlay function it calls first,
 * because calling one before it loads blocks the task until it does. */
int x70_osd_code_loaded(const void *function);

/* Tight rows of straight-alpha A,B,G,R pixels in the passive overlay pass.
 * Keep the source valid until the pass completes. */
static inline void FM_Osd_drawBitmap(int x, int y, const unsigned int *pixels,
                                     unsigned int width, unsigned int height)
{
    x70_osd_image(x, y, pixels, width, height, width);
}

#endif
