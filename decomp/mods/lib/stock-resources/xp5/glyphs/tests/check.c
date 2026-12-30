/* The X-Processor 5 glyph backend against a stand-in for the font part.
 *
 * The stand-in answers a font identity the check sets and rasterizes square
 * cells whose side depends on the size (10 at 24, 126 at 25 and 26: four of
 * those fill a page), fails for 'X', and can change the font while it
 * rasterizes. The check holds the part to: the cache gets the owner's pages
 * and only those (the others absent, their bytes untouched), the cache is
 * emptied when the font changes and kept while none is loaded, wanted
 * glyphs are drawn once each in batches per size, a full cache is emptied
 * once and filled again with everything still wanted, a second full one in
 * a row is given up, a busy cache gets its entries queued again, and the
 * rasterizer lib/glyphs asks for is the font part's. */
#include <assert.h>
#include <string.h>
#include "fm_stock_resources_font.h"
#include "fm_stock_resources_glyphs.h"
#include "x70_glyphs.h"

enum { PAGE_BYTES = X70_GLYPHS_PAGE_BYTES, MARK = 0x5a };

static unsigned int identity = 6, change_to, rasterized[128], begins, ends;
static unsigned int change_at;
static void *given_scratch;
static unsigned int given_bytes;
static unsigned char alpha[126 * 126];
static struct x70_glyph_bitmap cell;

unsigned int FM_StockResources_fontIdentity(void) { return identity; }

void FM_StockResources_fontSetScratch(void *scratch, unsigned int bytes)
{
    given_scratch = scratch;
    given_bytes = bytes;
}

static int begin(const char *utf8, unsigned int length, unsigned int size, void **context)
{
    (void)utf8;
    (void)length;
    (void)size;
    ++begins;
    *context = &cell;
    return identity ? 0 : -1;
}

static int rasterize(unsigned int code, unsigned int size, struct x70_glyph_bitmap **glyph,
                     void *context)
{
    unsigned int side = X70_GLYPH_HEIGHT(size) == 24 ? 10u : 126u;
    assert(context == &cell);
    if (code < 128) ++rasterized[code];
    if (change_at && code == change_at) identity = change_to;
    if (code == 'X') return -1;
    memset(alpha, (int)(code & 0xffu), side * side);
    cell = (struct x70_glyph_bitmap){.width = side, .height = side, .advance = side * X70_GLYPH_SUBPIXEL,
                                     .alpha = alpha, .texels_per_pixel = 1};
    *glyph = &cell;
    return 0;
}

static int end(void *context)
{
    assert(context == &cell);
    ++ends;
    return 0;
}

static const struct x70_glyph_rasterizer stand_in = {
    .begin = begin, .rasterize = rasterize, .end = end,
};

const struct x70_glyph_rasterizer *FM_StockResources_fontRasterizer(void) { return &stand_in; }

static unsigned char pages[X70_GLYPHS_PAGES][PAGE_BYTES] __attribute__((aligned(16)));
static unsigned char scratch[1024] __attribute__((aligned(16)));
static struct x70_glyphs cache;
static struct x70_glyph_wants wants;

static int absent_untouched(unsigned int count)
{
    unsigned int page, i;
    for (page = count; page < X70_GLYPHS_PAGES; ++page)
        for (i = 0; i < PAGE_BYTES; ++i)
            if (pages[page][i] != MARK) return 0;
    return 1;
}

static void attach(struct FM_StockGlyphs *owner, unsigned int count)
{
    memset(pages, MARK, sizeof pages);
    wants.head = wants.tail = wants.dropped = 0;
    memset(rasterized, 0, sizeof rasterized);
    identity = 6;
    change_at = 0;
    assert(FM_StockResources_glyphsAttach(owner, &cache, pages, count, scratch, sizeof scratch,
                                          -2) == 0);
}

static void want(const char *codes, unsigned int size)
{
    while (*codes) assert(x70_glyph_wants_add(&wants, (unsigned char)*codes++, size) == 0);
}

static int cached(const char *codes, unsigned int size)
{
    while (*codes)
        if (!x70_glyphs_find(&cache, (unsigned char)*codes++, size)) return 0;
    return 1;
}

static void frame(void)
{
    assert(x70_glyphs_frame_begin(&cache));
    x70_glyphs_read_end(&cache);
    x70_glyphs_frame_end(&cache);
}

int main(void)
{
    struct FM_StockGlyphs owner;
    unsigned int page;

    assert(x70_glyphs_rasterizer() == FM_StockResources_fontRasterizer());

    /* Memory the cache cannot use. */
    assert(FM_StockResources_glyphsAttach(&owner, &cache, pages, 0, scratch, 64, 0) == -1);
    assert(FM_StockResources_glyphsAttach(&owner, &cache, pages, X70_GLYPHS_PAGES + 1, scratch,
                                          64, 0) == -1);
    assert(FM_StockResources_glyphsAttach(&owner, &cache, 0, 1, scratch, 64, 0) == -1);
    assert(FM_StockResources_glyphsAttach(&owner, &cache, pages[0] + 8, 1, scratch, 64, 0) == -1);
    assert(FM_StockResources_glyphsAttach(&owner, &cache, pages, 1, 0, 64, 0) == -1);
    assert(FM_StockResources_glyphsAttach(&owner, &cache, pages, 1, scratch + 1, 64, 0) == -1);
    assert(FM_StockResources_glyphsAttach(&owner, &cache, pages, 1, scratch, 0, 0) == -1);
    assert(!given_scratch);

    /* Two pages: the others absent, the scratch handed to the font part. */
    attach(&owner, 2);
    assert(owner.cache == &cache && owner.pages == 2 && owner.identity == 0);
    assert(given_scratch == scratch && given_bytes == sizeof scratch);
    assert(cache.pages == pages && cache.tracking == -2 && cache.count == 0);
    for (page = 0; page < X70_GLYPHS_PAGES; ++page)
        assert(cache.page_state[page].state ==
               (page < 2 ? X70_GLYPH_PAGE_FREE : X70_GLYPH_PAGE_ABSENT));
    assert(x70_glyphs_free_pages(&cache) == 2);

    /* Wanted glyphs, once each, in one batch per size. */
    want("ABCA", 24);
    want("AB", 25);
    begins = ends = 0;
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(cached("ABC", 24) && cached("AB", 25));
    assert(rasterized['A'] == 2 && rasterized['C'] == 1 && begins == 2 && ends == 2);
    assert(owner.inserted == 5 && owner.identity == 6 && owner.flushes == 0);
    assert(!x70_glyph_wants_pending(&wants));
    /* Wanted again but cached: nothing drawn, nothing changed. */
    want("AB", 24);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 0);
    assert(rasterized['A'] == 2 && begins == 2);
    assert(absent_untouched(2));

    /* No font loaded: the glyphs are kept. Another font: emptied once. */
    identity = 0;
    assert(FM_StockResources_glyphsFollowFont(&owner) == 0 && cached("ABC", 24));
    identity = 4;
    assert(FM_StockResources_glyphsFollowFont(&owner) == 1);
    assert(cache.count == 0 && owner.identity == 4 && owner.flushes == 1);
    assert(FM_StockResources_glyphsFollowFont(&owner) == 0 && owner.flushes == 1);
    /* A reader holds the cache: the font is followed later. */
    want("A", 24);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1 && cached("A", 24));
    identity = 1;
    assert(x70_glyphs_read_begin(&cache));
    assert(FM_StockResources_glyphsFollowFont(&owner) == -1 && owner.identity == 4);
    x70_glyphs_read_end(&cache);
    assert(FM_StockResources_glyphsFollowFont(&owner) == 1 && owner.identity == 1);
    /* A serve follows the font before it draws, and after: here stock's
     * font changes while 'Q' is drawn, so what the batch drew is stale. */
    want("P", 24);
    identity = 2;
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(owner.flushes == 3 && owner.identity == 2 && cached("P", 24));
    change_at = 'Q';
    change_to = 3;
    want("PQR", 24);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(owner.flushes == 4 && owner.identity == 3 && cache.count == 0);
    change_at = 0;

    /* The engine refuses a glyph: counted, the next batch still drawn. */
    want("X", 24);
    want("Z", 25);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(owner.failed == 1 && cached("Z", 25) && !x70_glyphs_find(&cache, 'X', 24));

    /* A busy cache: every entry is queued again for the next serve. */
    attach(&owner, 2);
    want("AB", 24);
    want("C", 25);
    assert(x70_glyphs_read_begin(&cache));
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 0);
    assert(owner.busy == 1 && cache.count == 0 && x70_glyph_wants_pending(&wants));
    assert(wants.head - wants.tail == 3);
    x70_glyphs_read_end(&cache);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1 && cached("AB", 24) && cached("C", 25));

    /* Two pages and frames: the least recently used page is evicted by the
     * cache itself, nothing is emptied. */
    attach(&owner, 2);
    want("abcd", 26);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1 && cache.count == 4);
    frame();
    want("efgh", 25);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(cached("efgh", 25) && owner.clears == 0 && cache.evictions == 1);
    assert(!cached("a", 26) && absent_untouched(2));

    /* One page holding an old screen: the new screen's glyphs empty it once. */
    attach(&owner, 1);
    want("abcd", 26);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1 && cache.count == 4);
    assert(owner.clears == 0 && owner.cleared_last == 0);
    want("xy", 24);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(owner.clears == 1 && owner.overflows == 0 && owner.cleared_last == 1);
    assert(cached("xy", 24) && cache.count == 2 && absent_untouched(1));
    /* The next serve that fits clears the mark. */
    want("z", 24);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1 && owner.cleared_last == 0);

    /* One page, a screen larger than the page: emptied once, everything
     * still wanted drawn again (the small glyphs of the first batch too),
     * then given up; the serve after that gives up at once, the one after
     * that may empty again. */
    attach(&owner, 1);
    want("ab", 24);
    want("efgh", 25);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(owner.clears == 1 && owner.overflows == 1 && owner.cleared_last == 1);
    assert(cached("efgh", 25) && !cached("a", 24) && rasterized['a'] == 2);
    want("ab", 24);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 0);
    assert(owner.clears == 1 && owner.overflows == 2 && owner.cleared_last == 0);
    want("ab", 24);
    assert(FM_StockResources_glyphsServe(&owner, &wants) == 1);
    assert(owner.clears == 2 && cached("ab", 24) && owner.cleared_last == 1);
    assert(absent_untouched(1));

    /* One text at a time, with the same handling. */
    attach(&owner, 1);
    assert(FM_StockResources_glyphsEnsure(&owner, "abcd", 4, 26) == 0 && cache.count == 4);
    assert(FM_StockResources_glyphsEnsure(&owner, "abcd", 4, 26) == 0 && rasterized['a'] == 1);
    assert(FM_StockResources_glyphsEnsure(&owner, "e", 1, 25) == 0);
    assert(owner.clears == 1 && cached("e", 25) && !cached("a", 26));
    assert(FM_StockResources_glyphsEnsure(&owner, "fghi", 4, 25) == X70_GLYPHS_FULL);
    assert(owner.clears == 1 && owner.overflows == 1 && cached("fgh", 25));
    identity = 5;
    assert(FM_StockResources_glyphsEnsure(&owner, "q", 1, 24) == 0);
    assert(owner.flushes == 1 && cache.count == 1 && cached("q", 24));
    assert(absent_untouched(1));
    return 0;
}
