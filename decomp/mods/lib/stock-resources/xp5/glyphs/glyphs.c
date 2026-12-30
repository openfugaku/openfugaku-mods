/* X-Processor 5: lib/glyphs' rasterizer and cache owner over stock's
 * resident font.
 *
 * x70_glyphs_rasterizer() answers the font part (stock-resources/xp5/font),
 * so the shared x70_glyphs_ensure walk draws each missing code point with
 * stock's own engine. The rest keeps a cache whose owner has little memory
 * and whose font changes with the camera's language:
 *
 * - the owner gives as few pages as it can spare; lib/glyphs' others are
 *   marked absent and never touched;
 * - the cache follows the resident font and is emptied when it changes;
 * - a full cache that cannot evict (one page, or every page drawn by the
 *   latest frame) is emptied once and filled again with what the screen
 *   wants; when the previous serve did that already, the rest is given up,
 *   so a screen larger than the cache is not laid out without end.
 *
 * Read and run in the emulator only; nothing here has run on a camera. */
#include "../../include/fm_stock_resources_glyphs.h"
#include "../../include/fm_stock_resources_font.h"
#include "x70_glyphs.h"

enum {
    /* Code points per batch of stock's engine (one configure and restore
     * of stock's text configuration each). */
    BATCH = 24,
};

const struct x70_glyph_rasterizer *x70_glyphs_rasterizer(void)
{
    return FM_StockResources_fontRasterizer();
}

int FM_StockResources_glyphsAttach(struct FM_StockGlyphs *owner, struct x70_glyphs *cache,
                                   void *pages, unsigned int page_count, void *scratch,
                                   unsigned int scratch_bytes, int tracking)
{
    unsigned int page;
    if (!owner || !cache || !page_count || page_count > X70_GLYPHS_PAGES || !scratch ||
        !scratch_bytes || ((unsigned long)scratch & 3u))
        return -1;
#ifdef X70_GLYPHS_EXTERNAL_PAGES
    if (!pages || ((unsigned long)pages & 15u))
        return -1;
#else
    if (pages)
        return -1;
#endif
    x70_glyphs_init_deferred(cache, tracking);
    for (page = page_count; page < X70_GLYPHS_PAGES; ++page)
        cache->page_state[page].state = X70_GLYPH_PAGE_ABSENT;
#ifdef X70_GLYPHS_EXTERNAL_PAGES
    cache->pages = (unsigned char (*)[X70_GLYPHS_PAGE_BYTES])pages;
#endif
    *owner = (struct FM_StockGlyphs){.cache = cache, .pages = page_count};
    FM_StockResources_fontSetScratch(scratch, scratch_bytes);
    return 0;
}

int FM_StockResources_glyphsFollowFont(struct FM_StockGlyphs *owner)
{
    unsigned int identity = FM_StockResources_fontIdentity();
    if (!owner || !owner->cache || !identity || identity == owner->identity)
        return 0;
    if (!owner->identity && !owner->cache->count) {
        owner->identity = identity;
        return 0;
    }
    if (!x70_glyphs_clear_idle(owner->cache))
        return -1;
    owner->identity = identity;
    ++owner->flushes;
    return 1;
}

/* x70_glyphs_ensure_clearing, counted: `*spent` is 1 once this serve, or the
 * one before it, emptied the cache. */
static int ensure_once(struct FM_StockGlyphs *owner, const char *utf8, unsigned int length,
                       unsigned int size, unsigned int *spent, int *cleared)
{
    const unsigned int before = *spent;
    const int result = x70_glyphs_ensure_clearing(owner->cache, utf8, length, size, spent);
    if (*spent != before) {
        *cleared = 1;
        ++owner->clears;
    }
    return result;
}

static void count_result(struct FM_StockGlyphs *owner, int result)
{
    if (result == X70_GLYPHS_FULL)
        ++owner->overflows;
    else if (result == X70_GLYPHS_BUSY)
        ++owner->busy;
    else if (result)
        ++owner->failed;
}

int FM_StockResources_glyphsEnsure(struct FM_StockGlyphs *owner, const char *utf8,
                                   unsigned int length, unsigned int size)
{
    unsigned int count, spent;
    int cleared = 0, result;
    if (!owner || !owner->cache || !utf8)
        return -1;
    if (FM_StockResources_glyphsFollowFont(owner) < 0)
        return X70_GLYPHS_BUSY;
    spent = owner->cleared_last;
    count = owner->cache->count;
    result = ensure_once(owner, utf8, length, size, &spent, &cleared);
    if (cleared)
        count = 0;
    if (owner->cache->count > count)
        owner->inserted += owner->cache->count - count;
    owner->cleared_last = (unsigned int)cleared;
    count_result(owner, result);
    return result;
}

/* The wanted glyphs the cache lacks, once each: the count. */
static unsigned int take_wants(struct FM_StockGlyphs *owner, struct x70_glyph_wants *wants,
                               struct x70_glyph_want *list)
{
    struct x70_glyph_want want;
    unsigned int count = 0, i;
    while (count < X70_GLYPH_WANTS && x70_glyph_wants_take(wants, &want)) {
        if (!want.size || x70_glyphs_find(owner->cache, want.code, want.size))
            continue;
        for (i = 0; i < count; ++i)
            if (list[i].code == want.code && list[i].size == want.size)
                break;
        if (i == count)
            list[count++] = want;
    }
    return count;
}

/* Batches of up to BATCH code points of one size, in list order. When a
 * batch empties the full cache, everything but that batch is drawn again.
 * On a busy cache the batch and every entry not yet drawn go back to
 * `wants`. */
static void ensure_list(struct FM_StockGlyphs *owner, struct x70_glyph_wants *wants,
                        const struct x70_glyph_want *list, unsigned int count, unsigned int *spent,
                        int *cleared)
{
    unsigned char taken[X70_GLYPH_WANTS];
    unsigned int members[BATCH], i = 0, j, n;
    for (j = 0; j < count; ++j)
        taken[j] = 0;
    while (i < count) {
        char utf8[BATCH * 4u + 1u];
        unsigned int size = list[i].size, length = 0;
        int result, was_cleared = *cleared;
        if (taken[i]) {
            ++i;
            continue;
        }
        for (j = i, n = 0; j < count && n < BATCH; ++j)
            if (!taken[j] && list[j].size == size) {
                taken[j] = 1;
                members[n++] = j;
                length += x70_utf8_encode(utf8 + length, list[j].code);
            }
        result = ensure_once(owner, utf8, length, size, spent, cleared);
        count_result(owner, result);
        if (result == X70_GLYPHS_BUSY) {
            for (j = 0; j < count; ++j)
                if (!taken[j])
                    (void)x70_glyph_wants_add(wants, list[j].code, list[j].size);
            for (j = 0; j < n; ++j)
                (void)x70_glyph_wants_add(wants, list[members[j]].code, list[members[j]].size);
            return;
        }
        if (*cleared && !was_cleared) {
            for (j = 0; j < count; ++j)
                taken[j] = 0;
            for (j = 0; j < n; ++j)
                taken[members[j]] = 1;
            i = 0;
        }
    }
}

int FM_StockResources_glyphsServe(struct FM_StockGlyphs *owner, struct x70_glyph_wants *wants)
{
    struct x70_glyph_want list[X70_GLYPH_WANTS];
    unsigned int count, glyphs, evictions, spent;
    int changed = 0, cleared = 0, follow;
    if (!owner || !owner->cache || !wants)
        return 0;
    follow = FM_StockResources_glyphsFollowFont(owner);
    if (follow < 0)
        return 0;
    changed = follow > 0;
    count = take_wants(owner, wants, list);
    if (!count)
        return changed;
    spent = owner->cleared_last;
    glyphs = owner->cache->count;
    evictions = owner->cache->evictions;
    ensure_list(owner, wants, list, count, &spent, &cleared);
    if (cleared)
        glyphs = 0;
    if (owner->cache->count > glyphs)
        owner->inserted += owner->cache->count - glyphs;
    if (cleared || owner->cache->count != glyphs || owner->cache->evictions != evictions)
        changed = 1;
    owner->cleared_last = (unsigned int)cleared;
    /* The font changed while the batches ran: what they drew is stale. */
    if (FM_StockResources_glyphsFollowFont(owner) > 0)
        changed = 1;
    return changed;
}
