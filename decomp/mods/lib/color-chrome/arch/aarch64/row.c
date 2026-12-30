/* One raster row of Color Chrome / FX Blue in C, for bodies without row.S
 * (AArch64). Same contract and arithmetic as row.S and law.py's integer model:
 *
 *   void x70_chrome_row(unsigned int *pairs, unsigned int count,
 *                       const unsigned int *map, const unsigned int *gates)
 *
 * For each packed Y0 Y1 Cb Cr word, at i = (Cr >> 1) << 7 | Cb >> 1:
 * w = map[i] = M | M << 8 | Dc << 16 | Db << 24; a word with Dc = Db = 0 is
 * unchanged. Else, for each Y, x = max(0, Y - M), gates[x] = Gc | Gb << 16 and
 * d = (Dc * Gc + Db * Gb + 128) >> 8 with signed 16-bit gate halves (SMLAD),
 * clamped to 0..255 (USAT), and Y becomes max(0, Y - d). Cb and Cr stay. */
#include "x70_color_chrome.h"

static unsigned int darken(unsigned int y, unsigned int m, unsigned int dc, unsigned int db,
                           const unsigned int *gates)
{
    unsigned int gate = gates[y > m ? y - m : 0];
    int d = ((int)dc * (short)(gate & 0xffffu) + (int)db * (short)(gate >> 16) + 128) >> 8;
    if (d < 0) d = 0;
    if (d > 255) d = 255;
    return y > (unsigned int)d ? y - (unsigned int)d : 0;
}

void x70_chrome_row(unsigned int *pairs, unsigned int count, const unsigned int *map,
                    const unsigned int *gates)
{
    for (; count; --count, ++pairs) {
        unsigned int p = *pairs;
        unsigned int w = map[(p >> 17 & 0x7fu) | (p >> 25) << 7];
        unsigned int dc = w >> 16 & 0xffu, db = w >> 24;
        if (!dc && !db) continue;
        *pairs = (p & 0xffff0000u)
            | darken(p & 0xffu, w & 0xffu, dc, db, gates)
            | darken(p >> 8 & 0xffu, w >> 8 & 0xffu, dc, db, gates) << 8;
    }
}

/* row.S's dense entry: in C the skip costs nothing, so it is the same row. */
void x70_chrome_row_dense(unsigned int *pairs, unsigned int count, const unsigned int *map,
                          const unsigned int *gates)
{
    x70_chrome_row(pairs, count, map, gates);
}
