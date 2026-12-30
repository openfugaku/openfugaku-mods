#include "fm_film_negative.h"

#define PAIRS 256u

void FM_Negative_expand(struct FM_Negative_tables *out)
{
    /* The packed rows are word pairs where out->chroma starts: by Cr, then by Cb. A row is at least as wide as its
     * pair, so the rows by Cb go first (they land past every pair) and the rows by Cr from the last (row i covers
     * pairs from i on), and each pair is read before its row is written. */
    const unsigned int *pair = (const unsigned int *)&out->chroma;
    const struct FM_Negative_entry *lut = &out->lut[0][0];
    unsigned int i, a, b;
    for (i = PAIRS; i--;) {
        a = pair[2 * (PAIRS + i)], b = pair[2 * (PAIRS + i) + 1];
        out->chroma.cb[i].b = lut + a;
        out->chroma.cb[i].g = (int)b;
    }
    for (i = PAIRS; i--;) {
        a = pair[2 * i], b = pair[2 * i + 1];
        out->chroma.cr[i].r = lut + a;
        out->chroma.cr[i].g = lut + b;
    }
}
