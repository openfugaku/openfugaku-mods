/* Run-length encoding for X-Processor 5 overlay rows (see osd_rle.h). */
#include "osd_rle.h"

static unsigned char *put_run(unsigned char *at, unsigned int color, unsigned int length)
{
    at[0] = (unsigned char)color;
    at[1] = (unsigned char)(color >> 8);
    at[2] = (unsigned char)(color >> 16);
    at[3] = (unsigned char)(color >> 24);
    at[4] = (unsigned char)(length - 1);
    return at + OSD_RLE_RUN_BYTES;
}

unsigned int osd_rle_encode_row(unsigned char *out, unsigned int capacity,
                                const unsigned char *source, unsigned int width,
                                const unsigned int *palette, const struct osd_rle_row *row)
{
    unsigned char *at = out, *end = out + capacity;
    unsigned int color = 0, length = 0;
    for (unsigned int x = 0; x < row->out_width; ++x) {
        unsigned int next = row->border;
        if (x >= row->left && x - row->left < row->scaled)
            next = palette[source[(unsigned long)(x - row->left) * width / row->scaled]];
        if (length && (next != color || length == OSD_RLE_MAX_RUN)) {
            if (end - at < (long)OSD_RLE_RUN_BYTES)
                return 0;
            at = put_run(at, color, length);
            length = 0;
        }
        color = next;
        ++length;
    }
    if (length) {
        if (end - at < (long)OSD_RLE_RUN_BYTES)
            return 0;
        at = put_run(at, color, length);
    }
    return (unsigned int)(at - out);
}

unsigned int osd_rle_encode_row_fixed(unsigned char *out, unsigned int capacity,
                                      const unsigned char *source, unsigned int width,
                                      const unsigned int *palette,
                                      const struct osd_rle_row *row)
{
    unsigned char *at = out, *end = out + capacity;
    unsigned int color = 0, length = 0;
    unsigned long run = 0;
    for (unsigned int x = 0; x < row->out_width; ++x) {
        unsigned int next = row->border;
        unsigned long key = ~0ul;  /* border pixels */
        if (x >= row->left && x - row->left < row->scaled) {
            key = (unsigned long)(x - row->left) * width / row->scaled;
            next = palette[source[key]];
        }
        if (length && (key != run || length == OSD_RLE_MAX_RUN)) {
            if (end - at < (long)OSD_RLE_RUN_BYTES)
                return 0;
            at = put_run(at, color, length);
            length = 0;
        }
        color = next;
        run = key;
        ++length;
    }
    if (length) {
        if (end - at < (long)OSD_RLE_RUN_BYTES)
            return 0;
        at = put_run(at, color, length);
    }
    return (unsigned int)(at - out);
}

/* Split long runs and join adjacent spans without expanding a scanline. */
static int append(unsigned char *out, unsigned int capacity, unsigned int *used,
                  unsigned int color, unsigned int length)
{
    while (length) {
        unsigned int pixels = length > OSD_RLE_MAX_RUN ? OSD_RLE_MAX_RUN : length;
        if (capacity - *used < OSD_RLE_RUN_BYTES)
            return 0;
        put_run(out + *used, color, pixels);
        *used += OSD_RLE_RUN_BYTES;
        length -= pixels;
    }
    return 1;
}

unsigned int osd_rle_overlay_row(unsigned char *out, unsigned int capacity,
                                 const unsigned char *in, unsigned int length, unsigned int width,
                                 const struct osd_rle_span *spans, unsigned int count, int under)
{
    if (length % OSD_RLE_RUN_BYTES)
        return 0;
    for (unsigned int i = 0; i < count; ++i) {
        if (spans[i].x1 < spans[i].x0 || (i && spans[i].x0 < spans[i - 1].x1))
            return 0;
    }

    unsigned int used = 0, x = 0, span = 0, pending = 0, color = 0;
    /* Stock represents a completely transparent row with a zero byte count. */
    for (unsigned int offset = 0; offset < length || (!length && !offset); offset += OSD_RLE_RUN_BYTES) {
        unsigned int pixels = width, stock = 0;
        if (length) {
            const unsigned char *run = in + offset;
            pixels = run[4] + 1u;
            stock = run[0] | (unsigned int)run[1] << 8 | (unsigned int)run[2] << 16 |
                    (unsigned int)run[3] << 24;
        }
        if (pixels > width - x)
            return 0;
        unsigned int end = x + pixels;
        while (x < end) {
            unsigned int next = stock, stop = end;
            while (span < count && spans[span].x1 <= x)
                ++span;
            if (span < count && !(under && (stock & 255u))) {
                const struct osd_rle_span *paint = &spans[span];
                if (x < paint->x0) {
                    if (paint->x0 < end)
                        stop = paint->x0;
                } else {
                    next = paint->color;
                    if (paint->x1 < end)
                        stop = paint->x1;
                }
            }
            if (next != color) {
                if (!append(out, capacity, &used, color, pending))
                    return 0;
                pending = 0;
                color = next;
            }
            pending += stop - x;
            x = stop;
        }
    }
    if (x != width || !append(out, capacity, &used, color, pending))
        return 0;
    return used;
}

/* Appends run bytes to at, or returns 0 when fewer than RUN_BYTES remain. */
static unsigned char *append_run(unsigned char *at, const unsigned char *end,
                                 unsigned int color, unsigned int length)
{
    if (!at || end - at < (long)OSD_RLE_RUN_BYTES)
        return 0;
    return put_run(at, color, length);
}

static unsigned int run_pixels(const unsigned char *run)
{
    return (unsigned int)run[4] + 1u;
}

static unsigned int run_color(const unsigned char *run)
{
    return (unsigned int)run[0] | (unsigned int)run[1] << 8 | (unsigned int)run[2] << 16 |
           (unsigned int)run[3] << 24;
}

unsigned int osd_rle_splice_row(unsigned char *out, unsigned int capacity,
                                const unsigned char *row, unsigned int row_bytes,
                                unsigned int x, const unsigned char *source,
                                unsigned int width, unsigned int scale,
                                const unsigned int *palette, unsigned int *span_offset)
{
    unsigned char *at = out;
    const unsigned char *end = out + capacity;
    unsigned long total = 0, span_end;
    unsigned int pos = 0, i, offset = 0;
    int span_done = 0;

    if (!width || !scale || row_bytes % OSD_RLE_RUN_BYTES)
        return 0;
    for (i = 0; i < row_bytes; i += OSD_RLE_RUN_BYTES)
        total += run_pixels(row + i);
    if (total != OSD_RLE_ROW_PIXELS)
        return 0;
    span_end = (unsigned long)x + (unsigned long)width * scale;
    if (x >= OSD_RLE_ROW_PIXELS || span_end > OSD_RLE_ROW_PIXELS)
        return 0;

    for (i = 0; i < row_bytes && at; i += OSD_RLE_RUN_BYTES) {
        unsigned int color = run_color(row + i);
        unsigned int start = pos, run_end = pos + run_pixels(row + i);
        pos = run_end;
        if (start < x)  /* part left of the span */
            at = append_run(at, end, color, (run_end < x ? run_end : x) - start);
        if (run_end > x && !span_done) {
            offset = (unsigned int)(at - out);
            for (unsigned int k = 0; k < width; ++k) {
                unsigned int left = scale, spot = palette[source[k]];
                while (left) {
                    unsigned int part = left < OSD_RLE_MAX_RUN ? left : OSD_RLE_MAX_RUN;
                    at = append_run(at, end, spot, part);
                    left -= part;
                }
            }
            span_done = 1;
        }
        if (run_end > span_end)  /* part right of the span */
            at = append_run(at, end, color, run_end - (start > span_end ? start : (unsigned int)span_end));
    }
    if (!at)
        return 0;
    *span_offset = offset;
    return (unsigned int)(at - out);
}

void osd_rle_recolor_span(unsigned char *span, const unsigned char *source,
                          unsigned int width, unsigned int scale,
                          const unsigned int *palette)
{
    unsigned int runs = (scale + OSD_RLE_MAX_RUN - 1) / OSD_RLE_MAX_RUN;
    for (unsigned int k = 0; k < width; ++k) {
        unsigned int color = palette[source[k]];
        for (unsigned int r = 0; r < runs; ++r) {
            span[0] = (unsigned char)color;
            span[1] = (unsigned char)(color >> 8);
            span[2] = (unsigned char)(color >> 16);
            span[3] = (unsigned char)(color >> 24);
            span += OSD_RLE_RUN_BYTES;
        }
    }
}
