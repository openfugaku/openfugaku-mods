#include "glyph_refusals.h"
#include "fm_elapsed.h"

void FM_FocalGlyphRefusals_add(struct FM_FocalGlyphRefusals *r, unsigned int count)
{
    r->left += count;
    r->tries = 0;
}

int FM_FocalGlyphRefusals_pending(const struct FM_FocalGlyphRefusals *r)
{
    return r->left && r->tries < FM_FOCAL_GLYPH_REFUSED_TRIES;
}

int FM_FocalGlyphRefusals_ask(struct FM_FocalGlyphRefusals *r, struct x70_glyphs *glyphs, unsigned int now,
                            volatile unsigned int *busy)
{
    struct x70_glyph_want batch[FM_FOCAL_GLYPH_REFUSED_BATCH];
    unsigned int before, left, i;
    int result = 0;
    if (!__sync_lock_test_and_set(&r->again, 0u) && !FM_FocalGlyphRefusals_pending(r)) return 0;
    before = x70_glyphs_refused(glyphs, r->from, batch, FM_FOCAL_GLYPH_REFUSED_BATCH);
    for (i = 0; i < FM_FOCAL_GLYPH_REFUSED_BATCH && r->from + i < before && result != X70_GLYPHS_BUSY; ++i) {
        char utf8[5];
        const unsigned int length = x70_utf8_encode(utf8, batch[i].code);
        result = x70_glyphs_ensure(glyphs, utf8, length, batch[i].size);
    }
    left = x70_glyphs_refused(glyphs, 0, 0, 0);
    r->asked_ms = now;
    r->left = left;
    if (left < before) {
        r->tries = r->from = 0;
        __sync_lock_test_and_set(&r->came, 1u);
    } else if (result != X70_GLYPHS_BUSY) {
        if (r->tries < FM_FOCAL_GLYPH_REFUSED_TRIES) ++r->tries;
        /* A letter the font never gives must not keep the others waiting. */
        r->from = r->from + i < left ? r->from + i : 0;
    }
    if (result == X70_GLYPHS_BUSY) *busy = 1;
    return left < before;
}

int FM_FocalGlyphRefusals_laidOut(struct FM_FocalGlyphRefusals *r, unsigned int now)
{
    if (!r->left || FM_FocalGlyphRefusals_pending(r) ||
        !FM_Elapsed_waited(now, r->asked_ms, FM_FOCAL_GLYPH_REFUSED_AGAIN_MS)) return 0;
    __sync_lock_test_and_set(&r->again, 1u);
    return 1;
}
