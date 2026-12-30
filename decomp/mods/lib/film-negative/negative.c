/* Still-image workers do not save vector registers. */
#if defined(__arm__) && defined(__ARM_ARCH_7A__) && !defined(__clang__)
#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif
#pragma GCC optimize("no-strict-aliasing", "no-tree-loop-distribute-patterns")
#endif
/* Color negative on packed Y0 Y1 Cb Cr pairs (full-range BT.601). Bit-exact
 * with model.negate_packed. */
#include "fm_film_negative.h"

static inline unsigned int negate(const struct FM_Negative_chroma *t, unsigned int w)
{
    unsigned int y0 = w & 255u, y1 = w >> 8 & 255u, cb = w >> 16 & 255u, cr = w >> 24;
    const struct FM_Negative_entry *r = t->cr[cr].r, *b = t->cb[cb].b;
    const struct FM_Negative_entry *g =
        (const struct FM_Negative_entry *)((const char *)t->cr[cr].g + t->cb[cb].g);
    unsigned int a0 = r[y0].a + g[y0].a + b[y0].a;
    unsigned int a1 = r[y1].a + g[y1].a + b[y1].a;
    unsigned int c = r[y0].b + g[y0].b + b[y0].b + r[y1].b + g[y1].b + b[y1].b;
    /* Y in the top byte of each pixel's a; the pair's Cb in bits 8..15 of
     * a0 + a1 (the low halves never carry); Cr in bits 8..15 of c. */
    return a0 >> 24 | (a1 & 0xff000000u) >> 16 | ((a0 + a1) & 0xff00u) << 8 | (c & 0xff00u) << 16;
}

unsigned int FM_Negative_word(const struct FM_Negative_chroma *table, unsigned int word)
{
    return negate(table, word);
}

#ifdef __arm__
/* row.S: the same arithmetic in 36 instructions per pair. */
void FM_Negative_row(unsigned int *pairs, unsigned int count, const struct FM_Negative_chroma *chroma);
_Static_assert(sizeof ((struct FM_Negative_chroma *)0)->cr == 2048 && sizeof(struct FM_Negative_entry) == 8,
               "row.S's table layout");
#endif

void FM_Negative_rows(const struct FM_Negative_chroma *table, unsigned char *rows,
                      unsigned int pairs, unsigned int count, unsigned int stride)
{
    for (; count; --count, rows += stride) {
#ifdef __arm__
        FM_Negative_row((unsigned int *)rows, pairs, table);
#else
        unsigned int *p = (unsigned int *)rows, *end = p + pairs;
        while (p < end) {
            *p = negate(table, *p);
            ++p;
        }
#endif
    }
}
