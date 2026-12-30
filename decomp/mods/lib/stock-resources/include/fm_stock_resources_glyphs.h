#ifndef FM_STOCK_RESOURCES_GLYPHS_H
#define FM_STOCK_RESOURCES_GLYPHS_H
/* lib/glyphs' cache filled from stock's own font at run time.
 *
 * On a body whose stock font engine this part drives (the X-Processor 5
 * bodies: fm_stock_resources_font.h), x70_glyphs_rasterizer() answers the
 * engine, so x70_glyphs_ensure draws text and stock's picture characters
 * (Unicode private use: tab icons, control pictures, film logos) into the
 * cache in the camera's own letters. Nothing of the font is stored: every
 * glyph comes from the camera's memory when it is wanted.
 *
 * The owner keeps one struct FM_StockGlyphs per cache and gives the cache
 * its memory: as few pages as it can spare (lib/glyphs' others are marked
 * absent) and the engine's scratch, from wherever it has room (an image's
 * zero-initialized data, a reserved stock region, a runtime's storage).
 *
 * Only one font is resident at a time: the font of the camera's language.
 * A cached glyph drawn by another font is stale, so the cache follows the
 * font (FM_StockResources_glyphsFollowFont) and is emptied when it changes.
 *
 * Every call runs on the task stock's font engine runs on (on the
 * X-Processor 5 bodies stock's UI task, where display updates end), never
 * inside one of stock's own text calls, and never while a frame drawn from
 * the cache is in flight on another task. */

struct x70_glyphs;
struct x70_glyph_wants;

struct FM_StockGlyphs {
    struct x70_glyphs *cache;
    /* Pages the owner gave, 1 to X70_GLYPHS_PAGES. */
    unsigned int pages;
    /* The font the cached glyphs come from (FM_StockResources_fontIdentity),
     * 0 before the first. */
    unsigned int identity;
    /* The last serve emptied a full cache: the next full one is given up
     * instead, so a screen that needs more than the cache holds is not laid
     * out again and again. */
    unsigned int cleared_last;
    /* Counts for checks and emulator runs. */
    unsigned int flushes;   /* emptied because the font changed */
    unsigned int clears;    /* emptied because the cache was full */
    unsigned int overflows; /* full and given up: glyphs left missing */
    unsigned int inserted;  /* glyphs a serve added */
    unsigned int failed;    /* batches the engine refused */
    unsigned int busy;      /* batches put back for the next serve */
};

/* Give `cache` its memory and start it empty: `page_count` pages of
 * X70_GLYPHS_PAGE_BYTES at `pages` (16-byte aligned; on a build that keeps
 * the pages inside struct x70_glyphs, `pages` must be 0 and the count only
 * limits them), and `scratch_bytes` of scratch for the engine
 * (FM_StockResources_fontScratchBytes of the largest glyph size used, or
 * less when no picture as wide as four cells is drawn). `tracking` is the
 * cache's font correction (X70_STOCK_FONT_TRACKING for stock's spacing, 0
 * for the engine's own advances). The memory stays the owner's; give it
 * back only after x70_glyphs_retire. 0, or -1 for a count, pointer or
 * alignment the cache cannot use. */
int FM_StockResources_glyphsAttach(struct FM_StockGlyphs *owner, struct x70_glyphs *cache,
                                   void *pages, unsigned int page_count, void *scratch,
                                   unsigned int scratch_bytes, int tracking);

/* Empty the cache when stock's resident font changed since its glyphs were
 * drawn (the camera's language changed its font): 1 when it was emptied
 * (lay the screen out again), 0 when nothing changed or no font is loaded
 * (the glyphs are kept until one is), -1 while a reader holds the cache
 * (call again later). */
int FM_StockResources_glyphsFollowFont(struct FM_StockGlyphs *owner);

/* Draw the glyphs a layout found missing (`wants`, as lib/glyphs' collector
 * queues them) into the cache, in batches per size; follows the font
 * first and after. A full cache is emptied once and filled again with
 * what is still wanted; when the previous serve already emptied it, the
 * rest is given up (counted in overflows) until the next serve. Entries a
 * busy cache refused are queued again. 1 when the cache changed (lay the
 * screen out again), 0 when it did not. */
int FM_StockResources_glyphsServe(struct FM_StockGlyphs *owner, struct x70_glyph_wants *wants);

/* x70_glyphs_ensure for one text, after following the font, with the same
 * handling of a full cache as a serve. 0 when every glyph of the text is
 * cached, else lib/glyphs' error. */
int FM_StockResources_glyphsEnsure(struct FM_StockGlyphs *owner, const char *utf8,
                                   unsigned int length, unsigned int size);

#endif
