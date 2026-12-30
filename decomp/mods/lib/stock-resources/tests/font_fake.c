/* A stand-in body for the interface: one 2 by 2 character, a font that is
 * there, and no other. A body's part is the only implementation. */
#include "fm_stock_resources_font.h"
#include "x70_glyphs.h"

static unsigned char *scratch;
static unsigned char coverage[4] = {0, 255, 255, 0};
static struct x70_glyph_bitmap cell = {.width = 2, .height = 2, .left = 1, .top = 3,
                                       .advance = 5 * X70_GLYPH_SUBPIXEL, .alpha = coverage,
                                       .texels_per_pixel = 1};

unsigned int FM_StockResources_fontScratchBytes(unsigned int size) { return size ? 8u : 0u; }
void FM_StockResources_fontSetScratch(void *memory, unsigned int bytes) { scratch = bytes ? memory : 0; }
unsigned int FM_StockResources_fontIdentity(void) { return scratch ? 6u : 0u; }

static int begin(const char *utf8, unsigned int length, unsigned int size, void **context)
{
    (void)utf8;
    (void)length;
    *context = scratch;
    return scratch && size ? 0 : -1;
}

static int rasterize(unsigned int code, unsigned int size, struct x70_glyph_bitmap **glyph,
                     void *context)
{
    (void)size;
    if (!context || code != 'A') return -1;
    *glyph = &cell;
    return 0;
}

static int end(void *context) { return context ? 0 : -1; }

static const struct x70_glyph_rasterizer rasterizer = {
    .begin = begin, .rasterize = rasterize, .end = end,
};
const struct x70_glyph_rasterizer *FM_StockResources_fontRasterizer(void) { return &rasterizer; }
