#ifndef LUT3D_H
#define LUT3D_H
/* A 3D table of delta nodes laid over the RGB cube, red fastest (r + size * (g + size * b)), applied to the still
 * plane's packed Y0 Y1 Cb Cr words. A lookup is at the mean word's full-range BT.601 R, G and B, each saturated to a
 * byte (R = Y + (359 Cr' + 128 >> 8), B = Y + (454 Cb' + 128 >> 8), G = Y - (183 Cr' + 88 Cb' + 128 >> 8), Cb' and
 * Cr' about 128), so every node is a color a picture can hold. A mean word is low by what its halvings dropped
 * (0.75 code a byte over 8 words, 0.5 over 4, and 0.25 more in the mean luma), and the three rounding terms add that
 * back, so a shared lookup reads the table at the span's colors.
 *
 * A node holds its change with fraction bits, so a cell's four nodes do not round a color's change one way: Cb in
 * bits 0-10 and Cr in bits 21-31, each (d + 128) * 8 and at most 2040, luma in bits 11-20, (d + 128) * 4 and at
 * most 1020 (LUT3D_RGB_NODE). Weights are in 1/32 of a cell.
 *
 * axis[a][v] for axis a (R, G, B) and byte v: Q8 fraction (0..256) << 23 | the axis' node stride in words << 13 |
 * the lower node's word offset along the axis. The three entries' sum holds the cell's offset in its low 13 bits,
 * and entries compare by fraction first. The grid goes to LUT3D_RGB_MAX (a 17^3 table is 19,652 bytes, past L1D).
 * lut3d_rgb_delta reads axis at 0, nodes at 3072 and the thresholds at 3076 and 3080. */
#define LUT3D_RGB_MAX 17
#define LUT3D_RGB_NODE(y4, cb8, cr8) ((unsigned int)(cb8) | (unsigned int)(y4) << 11 | (unsigned int)(cr8) << 21)
extern const unsigned char FM_Lut3dPreparedKnots[3 * LUT3D_RGB_MAX];
struct lut3d_rgb {
    unsigned int axis[3][256];
    const unsigned int *nodes;
    /* lut3d_rgb_delta's edge thresholds: sum of |byte - mean byte| over 4 and 8 words. */
    unsigned int sad4, sad8;
};
/* knots: NULL for evenly spaced nodes, or 3 x size bytes (R, G, B), each axis rising strictly from 0 to 255: the
 * byte value of every node. */
int lut3d_rgb_init(struct lut3d_rgb *, const unsigned int *nodes, unsigned int size, const unsigned char *knots,
                   unsigned int sad4, unsigned int sad8);
/* One lookup per 8 words at their byte mean, its change added to all 16 pixels, saturated. One per 4 words where
 * words 0, 2, 5 and 7 differ from the mean by more than sad8 (sum of absolute byte differences) or the chroma of the
 * first and last word by more than sad8 / 8; and one per word where a half's 4 words differ by more than sad4 or its
 * ends by more than sad4 / 8. end - words is a multiple of 32 bytes.
 *
 * round is what a lookup adds to its blended change (in 1/256 code, 0..255, in both halves of the word) before
 * dropping the fraction. LUT3D_ROUND_NEAREST rounds every lookup alike, so a flat area whose change is 0.4 code
 * gets none of it. A caller that walks a plane row by row passes lut3d_delta_round(row): the constant steps
 * through eight levels over eight rows, and the rows' mean keeps the fraction to an eighth of a code. */
#define LUT3D_ROUND_NEAREST 0x00800080u
static inline unsigned int lut3d_delta_round(unsigned int row)
{
    static const unsigned char level[8] = {16, 144, 80, 208, 48, 176, 112, 240};
    return level[row & 7u] * 0x00010001u;
}
void lut3d_rgb_delta(const struct lut3d_rgb *, unsigned int *words, const unsigned int *end, unsigned int round);
/* The live walk's span rule, as FM_Lut3dLiveDelta and FM_Lut3dNeonDelta run it: 8 words share a lookup while the
 * sum over all 8 stays within sad8, and 4 within sad4 (no ends test). Its host reference and fallback. */
void lut3d_rgb_delta_live(const struct lut3d_rgb *, unsigned int *words, const unsigned int *end, unsigned int round);
/* Evaluate each distinct input word without the shared-span mean bias.
 * The row may have any number of complete Y0 Y1 Cb Cr words. */
void lut3d_rgb_exact(const struct lut3d_rgb *, unsigned int *words, const unsigned int *end, unsigned int round);
/* Dither fractional still corrections in smooth regions at the final byte
 * rounding. pair and row are image coordinates, in packed pairs and pixels. */
void lut3d_rgb_still_dither(const struct lut3d_rgb *, unsigned int *begin, unsigned int *end,
                            unsigned int pair, unsigned int row, int exact);
/* Feather the color correction of adjacent 8-word spans over two pairs on
 * either side. Edges stores two unmodified words per seam, at offsets
 * (7, 8), (15, 16), ... in the original row. A real image edge is left
 * intact. The still plane keeps its original kernel. */
void FM_Lut3dSmoothSpans(unsigned int *words, const unsigned int *edges, unsigned int count);
/* Transform a row from the row above it. above_in and above_out are that row before and after its transform. Each
 * 8-word span within sad8 (sum of absolute byte differences) of the input above takes the change above, saturated;
 * runs of other spans go through the delta walk (FM_Lut3dLiveDelta on ARMv7-A, lut3d_rgb_delta_live elsewhere) with
 * round. count is a multiple of 8. */
void FM_Lut3dReuseRow(const struct lut3d_rgb *, unsigned int *words, const unsigned int *above_in,
                      const unsigned int *above_out, unsigned int count, unsigned int round);
/* Same contract on ARMv7-A with NEON. Call from an aligned, VFP-qualified task.
 * LiveDelta uses the A32 span walk and NEON for high-variance half-spans. */
void FM_Lut3dLiveDelta(const struct lut3d_rgb *, unsigned int *words, const unsigned int *end,
                      unsigned int round);
void FM_Lut3dNeonDelta(const struct lut3d_rgb *, unsigned int *words, const unsigned int *end,
                      unsigned int round);
/* out: a size^3 LUT3D_RGB_NODE table (nodes, size and knots as lut3d_rgb_init's; knots 0 for even spacing) with
 * each node's output chroma about neutral times level / 128, its change in luma kept: COLOR's chroma level after
 * a table. A node's color is its full-range BT.601 YCbCr, the chroma in 1/8192 code (Cb -1382 R - 2714 G + 4096 B,
 * Cr 4096 R - 3430 G - 666 B), the new change rounded to an eighth and saturated. out may be nodes. */
void lut3d_rgb_with_color(unsigned int *out, const unsigned int *nodes, unsigned int size,
                          const unsigned char *knots, unsigned int level);
/* Scale each delta node's (dY, dCb, dCr) by percent / 100 (0..100) with symmetric
 * rounding. Because LUT3D_RGB_NODE stores deltas around (512, 1024, 1024), this
 * linearly blends the LUT toward identity with zero per-pixel runtime cost.
 * out may equal nodes. */
void lut3d_rgb_scale_opacity(unsigned int *out, const unsigned int *nodes,
                             unsigned int count, unsigned int percent);
#endif
