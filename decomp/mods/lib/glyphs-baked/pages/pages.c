#include "fm_baked_pages.h"

#ifdef X70_GLYPHS_EXTERNAL_PAGES

int FM_BakedPages_attach(struct x70_glyphs *cache, const struct x70_glyph *glyphs,
                         unsigned int count, const unsigned char *pages,
                         unsigned int pages_bytes, int tracking)
{
    unsigned int index, page;
    if (!cache)
        return -1;
    x70_glyphs_init_deferred(cache, tracking);
    cache->pages = 0;
    if (!glyphs || !pages || count > X70_GLYPHS_MAX)
        return -1;
    for (index = 0; index < count; ++index) {
        const struct x70_glyph *glyph = &glyphs[index];
        const struct x70_glyph *before = index ? glyph - 1 : 0;
        if (before && (before->size > glyph->size ||
                       (before->size == glyph->size && before->code >= glyph->code)))
            return -1;
        if (glyph->page >= X70_GLYPHS_PAGES || (unsigned int)glyph->x + glyph->w > X70_GLYPHS_PAGE ||
            (unsigned int)glyph->y + glyph->h > X70_GLYPHS_PAGE ||
            (glyph->w && glyph->h &&
             (glyph->page * X70_GLYPHS_PAGE + glyph->y + glyph->h) * X70_GLYPHS_PAGE > pages_bytes))
            return -1;
    }
    for (index = 0; index < count; ++index)
        cache->glyphs[index] = glyphs[index];
    cache->count = count;
    /* Read-only from here on: every page is full, so no shelf takes a cell. */
    for (page = 0; page < X70_GLYPHS_PAGES; ++page) {
        cache->page_state[page].state = X70_GLYPH_PAGE_FILLED;
        cache->page_state[page].shelf_y = X70_GLYPHS_PAGE;
    }
    cache->pages = (unsigned char (*)[X70_GLYPHS_PAGE_BYTES])(unsigned long)pages;
    return 0;
}

#endif
