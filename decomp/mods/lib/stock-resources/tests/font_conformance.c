/* The interface's contract, against the stand-in body: no font before the
 * caller gives scratch, then a batch that rasterizes one character with its
 * ink placed from the pen and the line's top. */
#include <assert.h>
#include "fm_stock_resources_font.h"
#include "x70_glyphs.h"

int main(void)
{
    static unsigned char scratch[8];
    const struct x70_glyph_rasterizer *rasterizer = FM_StockResources_fontRasterizer();
    struct x70_glyph_bitmap *glyph = 0;
    void *context = 0;
    assert(rasterizer && rasterizer->begin && rasterizer->rasterize && rasterizer->end);
    assert(FM_StockResources_fontIdentity() == 0);
    assert(rasterizer->begin("A", 1, 20, &context) == -1);
    assert(FM_StockResources_fontScratchBytes(20) == 8 && FM_StockResources_fontScratchBytes(0) == 0);
    FM_StockResources_fontSetScratch(scratch, sizeof scratch);
    assert(FM_StockResources_fontIdentity() != 0);
    assert(rasterizer->begin("A", 1, 20, &context) == 0);
    assert(rasterizer->rasterize('A', 20, &glyph, context) == 0 && glyph);
    assert(glyph->width == 2 && glyph->height == 2 && glyph->left == 1 && glyph->top == 3);
    assert(glyph->advance == 5 * X70_GLYPH_SUBPIXEL && glyph->alpha[1] == 255);
    assert(rasterizer->rasterize('B', 20, &glyph, context) == -1);
    assert(rasterizer->end(context) == 0);
    FM_StockResources_fontSetScratch(0, 0);
    assert(FM_StockResources_fontIdentity() == 0);
    return 0;
}
