#ifndef X70_COLOR_SPACE_H
#define X70_COLOR_SPACE_H
/* sRGB <-> Adobe RGB (1998) on a packed Y0 Y1 Cb Cr raster (camera-independent), in place.
 *
 * Per pixel: full-range BT.601 YCbCr -> R, G, B in 1/16 codes (clamped) -> the input encoding's decode, linear
 * between the codes (Q16) -> the linear 3 x 3 between the primaries (Q14) -> the output encoding, rounded to the
 * nearest code -> YCbCr. To sRGB is the X100VI's color-space block, which truncates its 8-bit Cb and Cr;
 * to Adobe RGB rounds them. RGB keeps its fractions: rounding it first would bias dark colors through the encoding's
 * curvature. The two spaces share their red and blue primaries, so G passes through, R mixes R and G and B mixes G
 * and B. Each pixel keeps its own Y; Cb and Cr are the mean of the pair's two pixels. Constants:
 * x70_color_space_tables.generated.h (generate.py). All arithmetic is 32-bit integer. */

enum { X70_COLOR_SPACE_TO_ADOBE_RGB, X70_COLOR_SPACE_TO_SRGB, X70_COLOR_SPACE_DIRECTIONS };

struct x70_color_space_tables {
    unsigned short decode[4096];    /* input value in 1/16 codes -> linear Q16, linear between the codes */
    unsigned char green[4096];      /* input G in 1/16 codes -> output code (G passes through) */
    unsigned char low[4096];        /* output code of linear Q16 x below 4096 */
    unsigned char high[4096];       /* of x >> 4 above (follows low: the row kernel reads both as one table) */
    int matrix[4];                  /* R from R, R from G, B from G, B from B (Q14) */
    int chroma_round;               /* added to Cb and Cr in Q23 before the shift: half a code, or 0 to truncate */
    /* Per chroma code, 1/16 codes: R - Y of Cr, B - Y of Cb; G - Y's parts of Cb (with the rounding) and of Cr
     * in Q16, whose sum >> 12 is the rounded whole. */
    int dr[256], db[256], dg_cb[256], dg_cr[256];
};

/* Fills `tables` for `direction`: 0, or -22 for an unknown direction. About 150 K instructions. */
int x70_color_space_prepare(unsigned int direction, struct x70_color_space_tables *tables);

/* `count` rows of `pairs` packed words each, `stride` bytes apart (word aligned). */
void x70_color_space_rows(const struct x70_color_space_tables *tables, unsigned char *rows, unsigned int pairs,
                          unsigned int count, unsigned int stride);

/* One packed word converted as x70_color_space_rows converts it. */
unsigned int x70_color_space_word(const struct x70_color_space_tables *tables, unsigned int word);

/* One color with its fractions kept, for a table's nodes: ycc is Y, Cb and Cr in 1/256 code, the chroma about
 * neutral, in place. The same decode, 3 x 3 and encoding, linear between the codes on both sides; to sRGB the chroma
 * is half a code lower, the mean of the block's truncation. Needs no tables. */
void x70_color_space_color(unsigned int direction, int ycc[3]);
#endif
