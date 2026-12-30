/* lib/osd-image: glyph lookup and text width over x70mod glyph tables (README.md). Pure
 * computation on the tables, so every body builds it, including those without x70_osd_image. */
#include "x70mod.h"
#include "x70_osd_image.h"

const struct x70mod_glyph *x70_osd_glyph(const struct x70mod_glyph *glyphs, unsigned int count, char ch)
{
    unsigned int i;

    for (i = 0; i < count; i++)
        if (glyphs[i].ch == (unsigned char)ch)
            return &glyphs[i];
    return 0;
}

int x70_osd_text_width(const struct x70mod_glyph *glyphs, unsigned int count, const char *text)
{
    const struct x70mod_glyph *g;
    int width = 0;

    for (; *text; text++)
        if ((g = x70_osd_glyph(glyphs, count, *text)) != 0)
            width += g->advance;
    return width;
}
