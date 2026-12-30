/* h3_fill.c: what the ARM has to add to the table of the DSP job clst-mm before h3_core.c can read it.  Not on the measuring card, where the ARM makes the whole table; for the fast card.
 *
 * merge3 leaves the picture at columns 202 .. 6453, rows 216 .. 4391 of A and repeats its edge pixels all around.  The DSP's table is right in rows of blocks 27 .. 548, columns 24 .. 807; everything else is made here, exactly:
 *   left / right    the 8 pixels of a row beside the picture are the edge pixel of that row, so are all further out: columns 0 .. 23 = column 24, 808 .. 831 = column 807
 *   above / below   every row there is picture row 216 (4391): smallest / largest of 8 neighbours of that ONE row (block row 27 covers eight different rows and is something else)
 * h3_coarse makes the 72-row table (h3_core.h, mmt) from the finished one: only worth it when the DSP does not do it. */
#include "h3_core.h"
#define FIRST 27u                       /* rows of blocks that the DSP does */
#define LAST 548u
#define TOP_ROW 216u                    /* first and last picture row in A */
#define LOW_ROW 4391u

static void sides(u8 *row) {            /* columns 0 .. 23 and 808 .. 831 of one row of the table */
    u32 *w = (u32 *)(void *)row, k, v;
    for (k = 0; k < 2u; k++) {          /* smallest, largest */
        v = row[32u + 16u * k + 8u] * X4;                         /* column 24 = group 1, place 8 */
        w[4u * k] = w[4u * k + 1u] = w[4u * k + 2u] = w[4u * k + 3u] = v;
        w[8u + 4u * k] = w[8u + 4u * k + 1u] = v;
        v = row[32u * 50u + 16u * k + 7u] * X4;                   /* column 807 = group 50, place 7 */
        w[8u * 50u + 4u * k + 2u] = w[8u * 50u + 4u * k + 3u] = v;
        w[8u * 51u + 4u * k] = w[8u * 51u + 4u * k + 1u] = w[8u * 51u + 4u * k + 2u] = w[8u * 51u + 4u * k + 3u] = v;
    }
}
static void one_row(u8 *d, const u8 *a) {                         /* a row of the table from one picture row that stands for all eight */
    u32 x, k;
    for (x = 24u; x < 808u; x++) {
        const u8 *p = a + 16u * x;
        u32 lo = 255u, hi = 0;
        for (k = 0; k < 16u; k += 1u + 2u * (k & 1u)) { u32 v = p[k]; if (v < lo) lo = v; if (v > hi) hi = v; }        /* Y0 Y1 Cb Cr */
        d[32u * (x >> 4) + (x & 15u)] = (u8)lo;
        d[32u * (x >> 4) + (x & 15u) + 16u] = (u8)hi;
    }
    sides(d);
}
void h3_fill(u8 *mm, const u8 *a, u32 a_pitch) {
    u32 y, i;
    for (y = FIRST; y <= LAST; y++) sides(mm + y * MM_PITCH);
    one_row(mm, a + TOP_ROW * a_pitch);
    one_row(mm + (LAST + 1u) * MM_PITCH, a + LOW_ROW * a_pitch);
    for (y = 1; y < FIRST; y++) for (i = 0; i < MM_PITCH / 4u; i++) ((u32 *)(void *)(mm + y * MM_PITCH))[i] = ((const u32 *)(const void *)mm)[i];
    for (y = LAST + 2u; y < BH; y++) for (i = 0; i < MM_PITCH / 4u; i++) ((u32 *)(void *)(mm + y * MM_PITCH))[i] = ((const u32 *)(const void *)(mm + (LAST + 1u) * MM_PITCH))[i];
}
void h3_coarse(const u8 *mm, u8 *mmt) {
    u32 y, g, n;
    for (y = 0; y < TH; y++) {
        const u32 *s = (const u32 *)(const void *)(mm + 8u * y * MM_PITCH);
        u32 *d = (u32 *)(void *)(mmt + y * MM_PITCH);
        for (g = 0; g < MM_PITCH / 4u; g++) {
            u32 v = s[g], b, m;
            for (n = 1; n < 8u; n++) {
                b = s[g + n * (MM_PITCH / 4u)];
                m = uhadd8(v, ~b) & TOP; m |= m - (m >> 7);       /* v > b */
                v = g & 4u ? b ^ ((v ^ b) & m) : v ^ ((v ^ b) & m);
            }
            d[g] = v;
        }
    }
}
