/* Three-shear rotation (Paeth): shear X by -tan(a/2), shear Y by sin(a),
 * shear X by -tan(a/2), each in place with the caller's scratch as small
 * staging buffers. Shifts are Q16 pixels around the frame center; luma is
 * linearly interpolated, chroma pairs are shifted by the same pixel shift
 * (half in pair units for a row shear, the pair-center shift for a column
 * shear). Angles clamp to the editor's +/-15 degrees in half-degree steps,
 * so sin(a) and tan(a/2) come from exact Q16 tables with zero floating-point
 * instructions (safe in XPP data_text / located-1).
 * Positive angle rotates the content clockwise as viewed (in row
 * coordinates a horizontal line then gains dy/dx = tan(a)).
 *
 * The column shear tiles columns (128, so the tile fits inside the Cortex-A7's
 * 32 KB L1 data cache) and row bands (128 rows), transposes each tile with 4x4
 * word transposes so both the interpolation loop and the plane rows stay
 * cache-local, and shifts each tile column in place; the interpolation itself
 * uses the exact (a * (65536 - frac) + b * frac + 32768) >> 16 form. */
#include "fm_plane_rotate.h"

#include <stdint.h>
#include <string.h>

#ifdef XPP_TARGET
#pragma GCC target("general-regs-only")
#endif

enum {
    PR_Q16 = 65536,
    PR_MAX_HALF_DEG = 30, /* clamp: +/-15 degrees */
    PR_COL_BLOCK = 128,   /* byte columns per tile (tile is ~19 KB, L1-resident) */
    PR_COL_ROWS = 128,    /* output rows per band */
    /* Band rows plus the shift spread across a 128-column block (64 pixels):
     * with the largest sine (30 half-degrees) the source row offset varies by
     * at most 17 rows; 24 rows of headroom keep every tile column 4-byte
     * aligned (PR_COL_WMAX = 152). */
    PR_COL_WMAX = PR_COL_ROWS + PR_COL_BLOCK / 8 + 8,
};

/* Exact interpolation: a + (((b - a) * frac + 32768) >> 16). */

#if defined(__arm__) || defined(__aarch64__)
/* The camera's -Os ARM build calls the out-of-line memcpy for every 4-byte
 * piece; byte accesses inline and are exact on any alignment. */
static inline __attribute__((always_inline)) uint32_t pr_get32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline __attribute__((always_inline)) void pr_put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
#else
static inline __attribute__((always_inline)) uint32_t pr_get32(const unsigned char *p)
{
    uint32_t v;
    memcpy(&v, p, 4u);
    return v;
}

static inline __attribute__((always_inline)) void pr_put32(unsigned char *p, uint32_t v)
{
    memcpy(p, &v, 4u);
}
#endif

static inline __attribute__((always_inline)) uint32_t pr_get32_aligned(const unsigned char *p)
{
    return *(const uint32_t *)(const void *)p;
}

static inline __attribute__((always_inline)) void pr_put32_aligned(unsigned char *p, uint32_t v)
{
    *(uint32_t *)(void *)p = v;
}

/* Interpolate a tile column band: n outputs from n+1 already window-clamped
 * source samples (src[i], src[i+1]). Safe in place when dst <= src (ascending
 * order reads src[i..i+4] before writing dst[i..i+3]). */
static void shift_band(const unsigned char *src, unsigned char *dst, int n, uint32_t ufrac)
{
    if (n <= 0) return;
    if (!ufrac) {
        if (src == dst) return;
        int i = 0;
        if ((((uintptr_t)src | (uintptr_t)dst) & 3u) == 0) {
            for (; i + 3 < n; i += 4)
                pr_put32_aligned(dst + i, pr_get32_aligned(src + i));
        }
        for (; i < n; ++i) dst[i] = src[i];
        return;
    }
    const int frac = (int)ufrac;
    int i = 0;
    int a = src[0];
    while (i < n && (((uintptr_t)(dst + i)) & 3u) != 0) {
        const int b = src[i + 1];
        dst[i] = (unsigned char)(a + (((b - a) * frac + PR_Q16 / 2) >> 16));
        a = b;
        ++i;
    }
    for (; i + 3 < n; i += 4) {
        const int b0 = src[i + 1];
        const uint32_t o0 = (uint32_t)(a + (((b0 - a) * frac + PR_Q16 / 2) >> 16));
        const int b1 = src[i + 2];
        const uint32_t o1 = (uint32_t)(b0 + (((b1 - b0) * frac + PR_Q16 / 2) >> 16));
        const int b2 = src[i + 3];
        const uint32_t o2 = (uint32_t)(b1 + (((b2 - b1) * frac + PR_Q16 / 2) >> 16));
        const int b3 = src[i + 4];
        const uint32_t o3 = (uint32_t)(b2 + (((b3 - b2) * frac + PR_Q16 / 2) >> 16));
        pr_put32_aligned(dst + i, o0 | (o1 << 8) | (o2 << 16) | (o3 << 24));
        a = b3;
    }
    for (; i < n; ++i) {
        const int b = src[i + 1];
        dst[i] = (unsigned char)(a + (((b - a) * frac + PR_Q16 / 2) >> 16));
        a = b;
    }
}

/* Output i reads source i - shift (Q16 pixels), clamped to the edge samples,
 * for a contiguous stream. Exact match of the byte-wise linear interpolation. */
static void shift_stream(const unsigned char *restrict src, unsigned char *restrict dst,
                         int count, int64_t shift_q16)
{
    const int64_t neg = -shift_q16;
    const int off = (int)(neg >> 16);
    const uint32_t frac = (uint32_t)(neg & 0xffff);
    int i0 = off < 0 ? -off : 0;
    int i1 = count - 1 - off;
    if (i0 > count) i0 = count;
    if (i1 > count) i1 = count;
    if (i1 < i0) i1 = i0;
    const unsigned char edge0 = src[0];
    for (int i = 0; i < i0; ++i) dst[i] = edge0;
    shift_band(src + i0 + off, dst + i0, i1 - i0, frac);
    const unsigned char edge1 = src[count - 1];
    for (int i = i1; i < count; ++i) dst[i] = edge1;
}

/* Exact rounded Q16 sin(h * 0.5 deg) and tan(h * 0.25 deg) for h = 0..30. */
static const uint16_t PR_SIN_Q16[PR_MAX_HALF_DEG + 1] = {
    0, 572, 1144, 1716, 2287, 2859, 3430, 4001, 4572, 5142, 5712,
    6281, 6850, 7419, 7987, 8554, 9121, 9687, 10252, 10817, 11380, 11943,
    12505, 13066, 13626, 14185, 14742, 15299, 15855, 16409, 16962
};

static const uint16_t PR_TAN_HALF_Q16[PR_MAX_HALF_DEG + 1] = {
    0, 286, 572, 858, 1144, 1430, 1716, 2002, 2289, 2575, 2861,
    3148, 3435, 3721, 4008, 4295, 4583, 4870, 5158, 5446, 5734, 6022,
    6310, 6599, 6888, 7177, 7467, 7757, 8047, 8337, 8628
};

static int clamp_angle(int half_degrees)
{
    if (half_degrees > PR_MAX_HALF_DEG) return PR_MAX_HALF_DEG;
    if (half_degrees < -PR_MAX_HALF_DEG) return -PR_MAX_HALF_DEG;
    return half_degrees;
}

static size_t pr_row_work_bytes(unsigned width)
{
    const unsigned pairs = (width + 1u) / 2u;
    return 2u * ((size_t)width + 2u * (size_t)pairs);
}

static size_t pr_col_work_bytes(void)
{
    return (size_t)PR_COL_BLOCK * PR_COL_WMAX +
           (size_t)PR_COL_BLOCK * (sizeof(int32_t) + sizeof(uint32_t));
}

size_t FM_PlaneRotate_scratchBytes(unsigned width, unsigned pitch_bytes, unsigned height)
{
    (void)pitch_bytes;
    (void)height;
    const size_t row = pr_row_work_bytes(width);
    const size_t col = (sizeof(uintptr_t) - 1u) + pr_col_work_bytes();
    return row > col ? row : col;
}

static void extract_pairs(const unsigned char *restrict row, unsigned count,
                          unsigned char *restrict lum, unsigned char *restrict cb,
                          unsigned char *restrict cr)
{
    if (((uintptr_t)row & 3u) == 0) {
        const uint32_t *const restrict rp = (const uint32_t *)(const void *)row;
        for (unsigned j = 0; j < count; ++j) {
            const uint32_t w = rp[j];
            lum[2u * j] = (unsigned char)w;
            lum[2u * j + 1u] = (unsigned char)(w >> 8);
            cb[j] = (unsigned char)(w >> 16);
            cr[j] = (unsigned char)(w >> 24);
        }
        return;
    }
    for (unsigned j = 0; j < count; ++j) {
        const uint32_t w = pr_get32(row + (size_t)j * 4u);
        lum[2u * j] = (unsigned char)w;
        lum[2u * j + 1u] = (unsigned char)(w >> 8);
        cb[j] = (unsigned char)(w >> 16);
        cr[j] = (unsigned char)(w >> 24);
    }
}

static void pack_pairs(unsigned char *restrict row, unsigned count,
                       const unsigned char *restrict lum, const unsigned char *restrict cb,
                       const unsigned char *restrict cr)
{
    if (((uintptr_t)row & 3u) == 0) {
        uint32_t *const restrict rp = (uint32_t *)(void *)row;
        for (unsigned j = 0; j < count; ++j) {
            rp[j] = (uint32_t)lum[2u * j] | (uint32_t)lum[2u * j + 1u] << 8 |
                    (uint32_t)cb[j] << 16 | (uint32_t)cr[j] << 24;
        }
        return;
    }
    for (unsigned j = 0; j < count; ++j) {
        const uint32_t word = (uint32_t)lum[2u * j] | (uint32_t)lum[2u * j + 1u] << 8 |
                              (uint32_t)cb[j] << 16 | (uint32_t)cr[j] << 24;
        pr_put32(row + (size_t)j * 4u, word);
    }
}

/* One row-shear stage: the content of row y moves by shift pixels, where
 * shift = -tan(a/2) * (y - cy) (cy = (height-1)/2, so 2y+1-height is
 * 2*(y-cy)). The row is extracted to the scratch arrays (luma, then Cb, then
 * Cr), shifted, and packed back per pair. */
static void shear_rows(unsigned char *restrict plane, unsigned width, unsigned height, unsigned pitch,
                       int32_t tan_q16, unsigned char *restrict rowbuf,
                       FM_PlaneRotateYield yield, void *yield_context)
{
    const unsigned pairs = (width + 1u) / 2u;
    unsigned char *const restrict lum = rowbuf;
    unsigned char *const restrict cb = lum + width;
    unsigned char *const restrict cr = cb + pairs;
    unsigned char *const restrict out_lum = cr + pairs;
    unsigned char *const restrict out_cb = out_lum + width;
    unsigned char *const restrict out_cr = out_cb + pairs;
    for (unsigned y = 0; y < height; ++y) {
        if (yield && (y & 127u) == 0) yield(yield_context);
        const int64_t shift_q16 = -(int64_t)tan_q16 * ((int64_t)(2u * y) + 1 - (int64_t)height) / 2;
        if (!shift_q16) continue;
        unsigned char *const row = plane + (size_t)y * pitch;
        const unsigned full = width / 2u;
        extract_pairs(row, full, lum, cb, cr);
        if (width & 1u) {
            const uint32_t w = pr_get32(row + (size_t)full * 4u);
            lum[2u * full] = (unsigned char)w;
            cb[full] = (unsigned char)(w >> 16);
            cr[full] = (unsigned char)(w >> 24);
        }
        shift_stream(lum, out_lum, (int)width, shift_q16);
        const int64_t chroma_shift = shift_q16 / 2;
        shift_stream(cb, out_cb, (int)pairs, chroma_shift);
        shift_stream(cr, out_cr, (int)pairs, chroma_shift);
        pack_pairs(row, full, out_lum, out_cb, out_cr);
        if (width & 1u) {
            uint32_t word = pr_get32(row + (size_t)full * 4u);
            word = (word & 0x0000ff00u) | (uint32_t)out_lum[2u * full] |
                   (uint32_t)out_cb[full] << 16 | (uint32_t)out_cr[full] << 24;
            pr_put32(row + (size_t)full * 4u, word);
        }
    }
}

/* 4x4 byte transpose of four words: input rows become output columns. */
static inline __attribute__((always_inline)) void pr_transpose4(uint32_t *x0, uint32_t *x1, uint32_t *x2, uint32_t *x3)
{
    const uint32_t a = *x0, b = *x1, c = *x2, d = *x3;
    const uint32_t t0 = (a & 0x00ff00ffu) | ((b & 0x00ff00ffu) << 8);
    const uint32_t t1 = ((a >> 8) & 0x00ff00ffu) | (b & 0xff00ff00u);
    const uint32_t t2 = (c & 0x00ff00ffu) | ((d & 0x00ff00ffu) << 8);
    const uint32_t t3 = ((c >> 8) & 0x00ff00ffu) | (d & 0xff00ff00u);
    *x0 = (t0 & 0xffffu) | (t2 << 16);
    *x1 = (t1 & 0xffffu) | (t3 << 16);
    *x2 = ((t0 >> 16) & 0xffffu) | (t2 & 0xffff0000u);
    *x3 = ((t1 >> 16) & 0xffffu) | (t3 & 0xffff0000u);
}

static void extract_block(const unsigned char *restrict plane, unsigned height, unsigned pitch,
                          unsigned bc0, unsigned len, int r0, unsigned wrows,
                          unsigned char *restrict tile)
{
    const int aligned = (((uintptr_t)plane | (uintptr_t)pitch | (uintptr_t)bc0) & 3u) == 0;
    unsigned w = 0;
    for (; w + 3 < wrows; w += 4) {
        const int R = r0 + (int)w;
        if (R >= 0 && R + 3 < (int)height) {
            const unsigned char *const p0 = plane + (size_t)R * pitch + bc0;
            const unsigned char *const p1 = p0 + pitch;
            const unsigned char *const p2 = p1 + pitch;
            const unsigned char *const p3 = p2 + pitch;
            unsigned char *tp = tile + w;
            unsigned c = 0;
            if (aligned) {
                for (; c + 3 < len; c += 4, tp += 4u * PR_COL_WMAX) {
                    uint32_t v0 = pr_get32_aligned(p0 + c), v1 = pr_get32_aligned(p1 + c);
                    uint32_t v2 = pr_get32_aligned(p2 + c), v3 = pr_get32_aligned(p3 + c);
                    pr_transpose4(&v0, &v1, &v2, &v3);
                    pr_put32_aligned(tp + 0u * PR_COL_WMAX, v0);
                    pr_put32_aligned(tp + 1u * PR_COL_WMAX, v1);
                    pr_put32_aligned(tp + 2u * PR_COL_WMAX, v2);
                    pr_put32_aligned(tp + 3u * PR_COL_WMAX, v3);
                }
            } else {
                for (; c + 3 < len; c += 4, tp += 4u * PR_COL_WMAX) {
                    uint32_t v0 = pr_get32(p0 + c), v1 = pr_get32(p1 + c);
                    uint32_t v2 = pr_get32(p2 + c), v3 = pr_get32(p3 + c);
                    pr_transpose4(&v0, &v1, &v2, &v3);
                    pr_put32_aligned(tp + 0u * PR_COL_WMAX, v0);
                    pr_put32_aligned(tp + 1u * PR_COL_WMAX, v1);
                    pr_put32_aligned(tp + 2u * PR_COL_WMAX, v2);
                    pr_put32_aligned(tp + 3u * PR_COL_WMAX, v3);
                }
            }
            for (; c < len; ++c, tp += PR_COL_WMAX) {
                tp[0] = p0[c];
                tp[1] = p1[c];
                tp[2] = p2[c];
                tp[3] = p3[c];
            }
        } else {
            for (int k = 0; k < 4; ++k) {
                const int Rk = r0 + (int)w + k;
                const int C = Rk < 0 ? 0 : (Rk >= (int)height ? (int)height - 1 : Rk);
                const unsigned char *row = plane + (size_t)C * pitch + bc0;
                for (unsigned c = 0; c < len; ++c) tile[(size_t)c * PR_COL_WMAX + w + (unsigned)k] = row[c];
            }
        }
    }
    for (; w < wrows; ++w) {
        int R = r0 + (int)w;
        if (R < 0) R = 0;
        else if (R >= (int)height) R = (int)height - 1;
        const unsigned char *row = plane + (size_t)R * pitch + bc0;
        for (unsigned c = 0; c < len; ++c) tile[(size_t)c * PR_COL_WMAX + w] = row[c];
    }
}

static void writeback_block(unsigned char *restrict base, unsigned pitch, unsigned bc0, unsigned len,
                            unsigned outrows, const unsigned char *restrict tile)
{
    const int aligned = (((uintptr_t)base | (uintptr_t)pitch | (uintptr_t)bc0) & 3u) == 0;
    unsigned y = 0;
    for (; y + 3 < outrows; y += 4) {
        unsigned char *const p0 = base + (size_t)y * pitch + bc0;
        unsigned char *const p1 = p0 + pitch;
        unsigned char *const p2 = p1 + pitch;
        unsigned char *const p3 = p2 + pitch;
        const unsigned char *tp = tile + y;
        unsigned c = 0;
        if (aligned) {
            for (; c + 3 < len; c += 4, tp += 4u * PR_COL_WMAX) {
                uint32_t v0 = pr_get32_aligned(tp + 0u * PR_COL_WMAX);
                uint32_t v1 = pr_get32_aligned(tp + 1u * PR_COL_WMAX);
                uint32_t v2 = pr_get32_aligned(tp + 2u * PR_COL_WMAX);
                uint32_t v3 = pr_get32_aligned(tp + 3u * PR_COL_WMAX);
                pr_transpose4(&v0, &v1, &v2, &v3);
                pr_put32_aligned(p0 + c, v0);
                pr_put32_aligned(p1 + c, v1);
                pr_put32_aligned(p2 + c, v2);
                pr_put32_aligned(p3 + c, v3);
            }
        } else {
            for (; c + 3 < len; c += 4, tp += 4u * PR_COL_WMAX) {
                uint32_t v0 = pr_get32_aligned(tp + 0u * PR_COL_WMAX);
                uint32_t v1 = pr_get32_aligned(tp + 1u * PR_COL_WMAX);
                uint32_t v2 = pr_get32_aligned(tp + 2u * PR_COL_WMAX);
                uint32_t v3 = pr_get32_aligned(tp + 3u * PR_COL_WMAX);
                pr_transpose4(&v0, &v1, &v2, &v3);
                pr_put32(p0 + c, v0);
                pr_put32(p1 + c, v1);
                pr_put32(p2 + c, v2);
                pr_put32(p3 + c, v3);
            }
        }
        for (; c < len; ++c, tp += PR_COL_WMAX) {
            p0[c] = tp[0];
            p1[c] = tp[1];
            p2[c] = tp[2];
            p3[c] = tp[3];
        }
    }
    for (; y < outrows; ++y) {
        unsigned char *row = base + (size_t)y * pitch + bc0;
        for (unsigned c = 0; c < len; ++c) row[c] = tile[(size_t)c * PR_COL_WMAX + y];
    }
}

/* The column-shear stage: byte columns 0,1 mod 4 are luma pixels, 2,3 mod 4 are
 * a chroma pair's Cb and Cr. Luma shifts by its pixel, chroma by its pair center,
 * in the same Q16 form: shift = sin(a) * unit / 2 with unit = 2*pos+1-W, where
 * pos is the pixel index for luma and the pair-center for chroma. Columns are
 * tiled and transposed so the source window of each column is contiguous; the
 * window rows are clamped at the plane edges, which reproduces write_shifted's
 * edge fill exactly. */
static void shear_columns(unsigned char *restrict plane, unsigned width, unsigned height, unsigned pitch,
                          int32_t sin_q16, unsigned char *restrict work,
                          FM_PlaneRotateYield yield, void *yield_context)
{
    unsigned char *const tile = work;
    int32_t *const offs = (int32_t *)(void *)(tile + (size_t)PR_COL_BLOCK * PR_COL_WMAX);
    uint32_t *const fracs = (uint32_t *)(void *)(offs + PR_COL_BLOCK);
    const unsigned total = 2u * width;
    unsigned bc0 = 0;
    while (bc0 < total) {
        /* Skip columns whose shift is exactly zero (the original leaves them alone). */
        int32_t first_shift;
        for (;;) {
            const int64_t unit = (bc0 & 3u) < 2u
                ? (int64_t)(2u * (((bc0 & ~3u) >> 1) + (bc0 & 1u))) + 1 - (int64_t)width
                : (int64_t)(bc0 & ~3u) + 2 - (int64_t)width;
            first_shift = (int32_t)((int64_t)sin_q16 * unit / 2);
            if (first_shift || ++bc0 >= total) break;
        }
        if (bc0 >= total) break;
        if (yield) yield(yield_context);
        const int block_sign = first_shift > 0 ? 1 : -1;
        unsigned len = 0;
        int minoff = 0, maxoff = 0;
        for (; len < PR_COL_BLOCK && bc0 + len < total; ++len) {
            const unsigned bc = bc0 + len;
            const int64_t unit = (bc & 3u) < 2u
                ? (int64_t)(2u * (((bc & ~3u) >> 1) + (bc & 1u))) + 1 - (int64_t)width
                : (int64_t)(bc & ~3u) + 2 - (int64_t)width;
            const int64_t shift_q16 = (int64_t)sin_q16 * unit / 2;
            if (shift_q16 && (shift_q16 > 0 ? 1 : -1) != block_sign) break;
            const int64_t neg = -shift_q16;
            const int off = (int)(neg >> 16);
            const uint32_t frac = (uint32_t)(neg & 0xffff);
            offs[len] = off;
            fracs[len] = frac;
            if (!len || off < minoff) minoff = off;
            if (!len || off > maxoff) maxoff = off;
        }
        const unsigned spread = (unsigned)(maxoff - minoff);
        /* Positive shifts read earlier rows, so process bands bottom-up; negative
         * shifts read later rows, so process them top-down. Both keep every source
         * row untouched until the band that needs it has read it. */
        const int descending = block_sign > 0;
        const unsigned nbands = (height + PR_COL_ROWS - 1u) / PR_COL_ROWS;
        for (unsigned bi = 0; bi < nbands; ++bi) {
            const unsigned band = descending ? nbands - 1u - bi : bi;
            const unsigned y0 = band * PR_COL_ROWS;
            const unsigned lb = height - y0 < PR_COL_ROWS ? height - y0 : PR_COL_ROWS;
            const unsigned wrows = lb + spread + 1u;
            const int r0 = (int)y0 + minoff;
            extract_block(plane, height, pitch, bc0, len, r0, wrows, tile);
            for (unsigned c = 0; c < len; ++c) {
                const unsigned d = (unsigned)(offs[c] - minoff);
                unsigned char *const col = tile + (size_t)c * PR_COL_WMAX;
                shift_band(col + d, col, (int)lb, fracs[c]);
            }
            writeback_block(plane + (size_t)y0 * pitch, pitch, bc0, len, lb, tile);
        }
        bc0 += len;
    }
}

void FM_PlaneRotate_rotate422(unsigned char *plane, unsigned width, unsigned height,
                              unsigned pitch_bytes, int angle_half_degrees,
                              void *scratch, size_t scratch_bytes,
                              FM_PlaneRotateYield yield, void *yield_context)
{
    const int half = clamp_angle(angle_half_degrees);
    if (!plane || !scratch || !width || !height || pitch_bytes < width * 2u || !half) return;
    if (scratch_bytes < FM_PlaneRotate_scratchBytes(width, pitch_bytes, height)) return;
    const unsigned mag = (unsigned)(half > 0 ? half : -half);
    const int32_t sin_q16 = half > 0 ? (int32_t)PR_SIN_Q16[mag] : -(int32_t)PR_SIN_Q16[mag];
    const int32_t tan_q16 = half > 0 ? (int32_t)PR_TAN_HALF_Q16[mag] : -(int32_t)PR_TAN_HALF_Q16[mag];
    unsigned char *base = (unsigned char *)scratch;
    uintptr_t colwork = ((uintptr_t)(base) + (sizeof(uintptr_t) - 1u)) &
                        ~(uintptr_t)(sizeof(uintptr_t) - 1u);
    shear_rows(plane, width, height, pitch_bytes, tan_q16, base, yield, yield_context);
    shear_columns(plane, width, height, pitch_bytes, sin_q16, (unsigned char *)colwork, yield, yield_context);
    shear_rows(plane, width, height, pitch_bytes, tan_q16, base, yield, yield_context);
}

/* Packed pair {Y0, Y1, Cb, Cr}: reversing the row also swaps the pair's two
 * luma bytes; chroma stays with its pair. */
static uint32_t mirror_pair(uint32_t word)
{
    return (word & 0xffff0000u) | ((word >> 8) & 0x000000ffu) | ((word & 0x000000ffu) << 8);
}

static void mirror_left_right(unsigned char *plane, unsigned width, unsigned height,
                              unsigned pitch, FM_PlaneRotateYield yield, void *yield_context)
{
    const unsigned pairs = width / 2u;
    for (unsigned y = 0; y < height; ++y) {
        if (yield && (y & 127u) == 0) yield(yield_context);
        uint32_t *row = (uint32_t *)(plane + (size_t)y * pitch);
        unsigned left = 0, right = pairs - 1u;
        for (; left < right; ++left, --right) {
            const uint32_t a = row[left], b = row[right];
            row[left] = mirror_pair(b);
            row[right] = mirror_pair(a);
        }
        if (left == right) row[left] = mirror_pair(row[left]);
    }
}

static void mirror_up_down(unsigned char *plane, unsigned width, unsigned height,
                           unsigned pitch, FM_PlaneRotateYield yield, void *yield_context)
{
    const unsigned words = width / 2u;
    for (unsigned y = 0; y < height / 2u; ++y) {
        if (yield && (y & 127u) == 0) yield(yield_context);
        uint32_t *top = (uint32_t *)(plane + (size_t)y * pitch);
        uint32_t *bottom = (uint32_t *)(plane + (size_t)(height - 1u - y) * pitch);
        for (unsigned i = 0; i < words; ++i) {
            const uint32_t word = top[i];
            top[i] = bottom[i];
            bottom[i] = word;
        }
    }
}

int FM_PlaneRotate_mirror422(unsigned char *plane, unsigned width, unsigned height,
                             unsigned pitch_bytes, int axis,
                             FM_PlaneRotateYield yield, void *yield_context)
{
    if (!plane || !width || !height || (width & 1u) || (height & 1u) ||
        pitch_bytes < width * 2u || (pitch_bytes & 3u) ||
        ((uintptr_t)plane & 3u))
        return 0;
    if (axis == FM_PLANE_MIRROR_LEFT_RIGHT) {
        mirror_left_right(plane, width, height, pitch_bytes, yield, yield_context);
        return 1;
    }
    if (axis == FM_PLANE_MIRROR_UP_DOWN) {
        mirror_up_down(plane, width, height, pitch_bytes, yield, yield_context);
        return 1;
    }
    return 0;
}
