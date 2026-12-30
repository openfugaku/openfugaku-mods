#ifndef X70_SMOOTH_SKIN_H
#define X70_SMOOTH_SKIN_H
/* SMOOTH SKIN EFFECT on a packed Y0 Y1 Cb Cr raster (camera-independent):
 * edge-preserving smoothing of the developed luma, in place.
 *
 * Quarter resolution. H is the sum of each 2 x 2 block of the luma (the last
 * row repeated when the height is odd) and Q the sum of each 2 x 2 block of H
 * (H's last row and column repeated when odd), 0..4080, the Q4 mean of a
 * 4 x 4 block. On Q, with replicated borders: B4 = (S * 7282 + 2^15) >> 16 and
 * B8 = (S * 2621 + 2^15) >> 16 of its 3 x 3 and 5 x 5 window sums S (Q4 means
 * of 12 x 12 and 20 x 20 pixels). The gate's variance V = min((S * 455 +
 * 2^11) >> 12, 65535) of the 3 x 3 window sum S of (((Q - B8)^2 + 128) >> 8)
 * + ((sum over the block's four H of (4 H - Q)^2 + 512) >> 10), in luma^2;
 * the block's gate index is V below 16, else 16 + 4 (n - 4) + ((V >> (n -
 * 2)) & 3) with n = floor(log2 V), so 0..63. With the level's band gains k
 * (1/128) of that index, the block's coarse and middle correction is
 *
 *     D = -((128 - k0) (B4 - B8) + (128 - k1) (Q - B4)).
 *
 * Full resolution. up() is 64 x the bilinear 4x of a quarter plane: each
 * pixel takes the two nearest blocks per axis (block centers at 4 i + 1.5,
 * clamped) with weights 3 / 5, 1 / 7, 7 / 1 and 5 / 3 in eighths for
 * phases 0..3, no rounding. With k2 of the pixel's own block,
 *
 *     Y' = clamp(Y + ((up(D) - (128 - k2) (1024 Y - up(Q)) + 2^16) >> 17), 0, 255).
 *
 * Low-variance texture is damped, edges keep their gain 128. Chroma never
 * changes. All arithmetic is 32-bit integer.
 *
 * The gains are fitted to the X100VI 1.31's WEAK and STRONG conversions of
 * the texture probe and batch 3's studio portrait, on this plane's scale.
 *
 * The caller owns caches; processing is in place, top to bottom: each row's
 * quarter-resolution inputs come from rows at least 16 below it. */

enum { X70_SMOOTH_SKIN_OFF, X70_SMOOTH_SKIN_WEAK, X70_SMOOTH_SKIN_STRONG, X70_SMOOTH_SKIN_LEVELS };
#define X70_SMOOTH_SKIN_BANDS 3
#define X70_SMOOTH_SKIN_GATES 64

/* The XPP path supports the 6000-pixel still plane and the X-Processor 4
 * path the 6240-pixel one (X-T3, X-S10). The EXR II path needs rings for
 * at most 4896 pixels. */
#ifndef X70_SMOOTH_SKIN_MAX_WIDTH
#ifdef XPP_TARGET
#define X70_SMOOTH_SKIN_MAX_WIDTH 6000u
#elif defined(XP4_TARGET)
#define X70_SMOOTH_SKIN_MAX_WIDTH 6240u
#else
#define X70_SMOOTH_SKIN_MAX_WIDTH 4896u
#endif
#endif
#define X70_SMOOTH_SKIN_HALF_MAX (X70_SMOOTH_SKIN_MAX_WIDTH / 2u)
#define X70_SMOOTH_SKIN_QUARTER_MAX ((X70_SMOOTH_SKIN_HALF_MAX + 1u) / 2u)
#define X70_SMOOTH_SKIN_CHUNK 128u                                   /* blocks of the output rows at a time */
/* Per-shot working memory, owned by the calling core: rings of the quarter rows still needed, by row number.
 * Rows with padding hold the row at [pad + j], replicated into the padding at both ends. */
struct x70_smooth_skin_scratch {
    unsigned short q[8][X70_SMOOTH_SKIN_QUARTER_MAX + 4];   /* Q, padding 2 */
    unsigned short spread[4][X70_SMOOTH_SKIN_QUARTER_MAX];
    unsigned int b48[4][X70_SMOOTH_SKIN_QUARTER_MAX];       /* B4 | B8 << 16 */
    unsigned int square[4][X70_SMOOTH_SKIN_QUARTER_MAX + 2]; /* the gate's terms, padding 1 */
    int d[4][X70_SMOOTH_SKIN_QUARTER_MAX + 2];              /* D, padding 1 */
    unsigned char fine[4][X70_SMOOTH_SKIN_QUARTER_MAX];      /* 128 - k2 */
    /* One chunk of an output row's vertical blends of D (+ 2^13) and Q, 8 x, from the block left of it. */
    int vd[X70_SMOOTH_SKIN_CHUNK + 2], vq[X70_SMOOTH_SKIN_CHUNK + 2];
    /* One chunk of a band row's column sums of Q (3 and 5 rows) and of a gate row's terms (3 rows). */
    unsigned int w[X70_SMOOTH_SKIN_CHUNK + 2];
    unsigned short v3[X70_SMOOTH_SKIN_CHUNK + 4], v5[X70_SMOOTH_SKIN_CHUNK + 4];
};

/* WEAK's and STRONG's band gains per gate index. */
extern const unsigned char x70_smooth_skin_gains[2][X70_SMOOTH_SKIN_BANDS][X70_SMOOTH_SKIN_GATES];

/* A band of rows first..last-1 of a raster another core may share, in place.
 * Row y reads the original luma of rows y - 19 .. y + 19 (clamped to the
 * raster): start reads every row above first it needs, and rows from y + 16
 * come in as the band reaches them. Rows edge_first .. edge_first +
 * edge_rows - 1 come from `edge` (packed as the raster, edge_stride bytes
 * apart), every other row from the raster, which must still hold it then. A
 * band over rows 0..s-1 reads rows s .. s + X70_SMOOTH_SKIN_EDGE_ROWS - 1
 * below it; a band from row s reads rows above it only in start. Any split
 * gives the bytes of x70_smooth_skin_apply. */
#define X70_SMOOTH_SKIN_EDGE_ROWS 19u
struct x70_smooth_skin_band {
    unsigned char *data;
    unsigned int width, height, stride, y, last;
    unsigned int quarters, q_next, band_next, d_next;       /* quarter rows, and the next of each to compute */
    const unsigned char *edge;
    unsigned int edge_stride, edge_first, edge_rows;
    struct x70_smooth_skin_scratch *scratch;
    /* The level's 128 - k per gate index: coarse, middle, fine. */
    unsigned char cut[X70_SMOOTH_SKIN_GATES][4];
};
/* 0, or -22 for OFF, an unknown level, bad geometry or an empty band. */
int x70_smooth_skin_start(struct x70_smooth_skin_band *band, unsigned char *data, unsigned int width,
                          unsigned int height, unsigned int stride, int level, unsigned int first, unsigned int last,
                          const unsigned char *edge, unsigned int edge_stride, unsigned int edge_first,
                          unsigned int edge_rows, struct x70_smooth_skin_scratch *scratch);
/* Writes rows band->y up to the end of its quarter row (at most 4) and moves past them (nothing once band->y is
 * band->last). */
void x70_smooth_skin_rows(struct x70_smooth_skin_band *band);

/* Smooths the raster (width pixels, even, at most MAX_WIDTH; height rows of
 * stride bytes) at level WEAK or STRONG. 0, or -22 for OFF, an unknown level
 * or bad geometry. */
int x70_smooth_skin_apply(unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                          int level, struct x70_smooth_skin_scratch *scratch);
#endif
