#ifndef OSD_RLE_H
#define OSD_RLE_H
/* X-H2 overlay buffers 0 and 1 (O224) hold one row per 3,648 bytes; a row is
 * a list of 5-byte runs (alpha, blue, green, red, length minus one) that
 * covers exactly 912 pixels. Palette entries hold those four color bytes
 * little-endian: alpha | blue << 8 | green << 16 | red << 24. */
#define OSD_RLE_RUN_BYTES 5u
#define OSD_RLE_MAX_RUN 256u
#define OSD_RLE_ROW_PIXELS 912u

struct osd_rle_row {
    unsigned int out_width;     /* pixels the row must cover (912) */
    unsigned int left, scaled;  /* source drawn over [left, left + scaled) */
    unsigned int border;        /* color outside it */
};

/* Encodes one row of width indexed pixels, scaled to row->scaled output
 * pixels, into out. Returns the bytes written, or 0 when the runs would not
 * fit in capacity. */
unsigned int osd_rle_encode_row(unsigned char *out, unsigned int capacity,
                                const unsigned char *source, unsigned int width,
                                const unsigned int *palette, const struct osd_rle_row *row);

/* Encodes like osd_rle_encode_row, but ends a run wherever the source pixel
 * changes (and every OSD_RLE_MAX_RUN pixels of border) instead of wherever
 * the color changes. Every run's length byte, and so the byte count, then
 * depends only on width and row: rewriting a row that is being displayed
 * changes colors, never where runs fall. */
unsigned int osd_rle_encode_row_fixed(unsigned char *out, unsigned int capacity,
                                      const unsigned char *source, unsigned int width,
                                      const unsigned int *palette,
                                      const struct osd_rle_row *row);

/* A span [x0, x1) of one color, for osd_rle_overlay_row. */
struct osd_rle_span {
    unsigned int x0, x1;
    unsigned int color;
};

/* Rewrites an encoded row with spans painted onto it, in one pass over the
 * row. in holds length bytes of runs that cover exactly width pixels, or length zero for a transparent row (in may then be null). Spans
 * are sorted by x0 and do not overlap (a span past width is clipped). With
 * under set, a span changes only transparent pixels (alpha byte 0), so what
 * the row already shows stays in front. Returns the bytes written to out, or
 * 0 when the row is malformed, the spans are unsorted or the runs would not
 * fit in capacity. Ported from Fuji Xcape's X-T5 OSD editor. */
unsigned int osd_rle_overlay_row(unsigned char *out, unsigned int capacity,
                                 const unsigned char *in, unsigned int length, unsigned int width,
                                 const struct osd_rle_span *spans, unsigned int count, int under);
/* Replaces output columns [x, x + width * scale) of one stock row with the
 * indexed pixels in source, each drawn scale output pixels wide, and writes
 * the result to out (distinct from row). The span uses a fixed layout: one run
 * per source pixel, or ceil(scale / OSD_RLE_MAX_RUN) runs when scale exceeds
 * OSD_RLE_MAX_RUN, so its byte length is
 * width * ceil(scale / OSD_RLE_MAX_RUN) * OSD_RLE_RUN_BYTES whatever the colors.
 * Stock runs crossing either edge are split; pixels outside the span are
 * unchanged. Returns the new byte count and stores the byte offset of the
 * span's first run in *span_offset. Returns 0 (out unspecified, writes stay
 * within capacity; *span_offset untouched) when row_bytes is not a multiple of
 * OSD_RLE_RUN_BYTES, the runs do not total OSD_RLE_ROW_PIXELS pixels, width or
 * scale is 0, the span does not fit in OSD_RLE_ROW_PIXELS, or the result
 * exceeds capacity. */
unsigned int osd_rle_splice_row(unsigned char *out, unsigned int capacity,
                                const unsigned char *row, unsigned int row_bytes,
                                unsigned int x, const unsigned char *source,
                                unsigned int width, unsigned int scale,
                                const unsigned int *palette, unsigned int *span_offset);

/* Rewrites the four color bytes of every run of a span written by
 * osd_rle_splice_row (span points at its first run) with the palette colors of
 * source; width and scale are those given to the splice. Length bytes and all
 * other bytes are untouched. */
void osd_rle_recolor_span(unsigned char *span, const unsigned char *source,
                          unsigned int width, unsigned int scale,
                          const unsigned int *palette);
#endif
