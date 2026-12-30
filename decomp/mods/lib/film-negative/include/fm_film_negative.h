#ifndef FM_FILM_NEGATIVE_H
#define FM_FILM_NEGATIVE_H
/* An unconverted C-41 color negative from a positive on packed Y0 Y1 Cb Cr
 * rasters (full-range BT.601), camera-independent: the picture as a scanner
 * would record its negative, inverted, on an orange-masked base, with the
 * film's low-contrast density curve. Standard inversion (sample the base,
 * divide it out, take density, per-channel auto levels) restores the
 * positive. The model and its numbers are model.py; the tables are
 * generated from it by Film Borders.
 *
 * Per pair: the pair's Cb and Cr pick each channel's table row (the
 * positive's R, G and B are Y plus a chroma offset), each pixel's Y indexes
 * it, and the entries' Y, Cb and Cr shares add up. Loads and adds only. */

#define FM_NEGATIVE_LUT_OFFSET 232     /* index = positive code + offset; covers -232..487 */
#define FM_NEGATIVE_LUT_SIZE 720

/* A channel's share: a = Y << 16 | Cb, b = Cr (1/256 code, biased). */
struct FM_Negative_entry {
    unsigned int a, b;
};

/* Table rows by the pair's chroma: R by Cr, B by Cb, G by both (its Cr row
 * plus its Cb offset in bytes). Each half is 2048 bytes. */
struct FM_Negative_chroma {
    struct { const struct FM_Negative_entry *r, *g; } cr[256];
    struct { const struct FM_Negative_entry *b; int g; } cb[256];
};

struct FM_Negative_tables {
    struct FM_Negative_entry lut[3][FM_NEGATIVE_LUT_SIZE];
    struct FM_Negative_chroma chroma;
};
/* Expand the packed row offsets in out->chroma in place after decompression.
 * The resulting row pointers borrow out->lut for the lifetime of the raster pass. */
void FM_Negative_expand(struct FM_Negative_tables *out);

/* One Y0 Y1 Cb Cr word (byte 0 Y0 ... byte 3 Cr) -> its negative. */
unsigned int FM_Negative_word(const struct FM_Negative_chroma *table, unsigned int word);

/* `count` rows of `pairs` words each, `stride` bytes apart, in place. Rows
 * are independent, so any split into row ranges gives the same bytes. `rows`
 * and `stride` are word-aligned. */
void FM_Negative_rows(const struct FM_Negative_chroma *table, unsigned char *rows,
                      unsigned int pairs, unsigned int count, unsigned int stride);

#endif
