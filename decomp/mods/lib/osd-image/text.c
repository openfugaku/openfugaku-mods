/* lib/osd-image: assets and glyph-sheet text on top of x70_osd_image (README.md). Body
 * independent: every body's object code (osd_image.c, xpp/osd_image.c) provides
 * x70_osd_image. */
#include "x70mod.h"
#include "x70_osd_image.h"

static int painter_ready(const struct x70_osd_painter *painter)
{
    return painter != 0 && painter->image != 0;
}

void FM_Osd_tintCoverage(unsigned char *pixels, const unsigned char *coverage,
                         unsigned int count, unsigned int rgb)
{
    unsigned int i;
    for (i = 0; i < count; ++i, pixels += 4) {
        pixels[0] = coverage[i];
        pixels[1] = (unsigned char)rgb;
        pixels[2] = (unsigned char)(rgb >> 8);
        pixels[3] = (unsigned char)(rgb >> 16);
    }
}

void x70_osd_paint_asset(const struct x70_osd_painter *painter, int x, int y,
                         const struct x70mod_image *image, unsigned int width, unsigned int height)
{
    if (!painter_ready(painter) || image == 0)
        return;
    painter->image(painter->context, x, y, image->pixels,
                   width ? width : image->width, height ? height : image->height, image->stride);
}

void x70_osd_paint_text(const struct x70_osd_painter *painter, int x, int y,
                        const struct x70mod_image *sheet, const struct x70mod_glyph *glyphs,
                        unsigned int count, const char *text)
{
    const struct x70mod_glyph *g;

    if (!painter_ready(painter) || sheet == 0 || text == 0)
        return;
    for (; *text; text++) {
        if ((g = x70_osd_glyph(glyphs, count, *text)) == 0)
            continue;
        painter->image(painter->context, x, y, (const unsigned char *)sheet->pixels + 4 * g->x,
                       g->width, sheet->height, sheet->stride);
        x += g->advance;
    }
}

static void native_image(void *context, int x, int y, const void *pixels,
                         unsigned int width, unsigned int height, unsigned int stride)
{
    (void)context;
    x70_osd_image(x, y, pixels, width, height, stride);
}

static const struct x70_osd_painter native_painter = {native_image, 0};

void x70_osd_asset(int x, int y, const struct x70mod_image *image, unsigned int width, unsigned int height)
{
    x70_osd_paint_asset(&native_painter, x, y, image, width, height);
}

void x70_osd_text(int x, int y, const struct x70mod_image *sheet, const struct x70mod_glyph *glyphs,
                  unsigned int count, const char *text)
{
    x70_osd_paint_text(&native_painter, x, y, sheet, glyphs, count, text);
}
