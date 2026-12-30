/* Host checks for the three-shear 4:2:2 rotation and its inscribed rectangle. */
#include "fm_plane_rotate.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static unsigned char *make_plane(unsigned h, unsigned pitch)
{
    unsigned char *p = malloc((size_t)pitch * h);
    assert(p);
    memset(p, 0xa5, (size_t)pitch * h); /* padding sentinel */
    return p;
}

static unsigned char luma(const unsigned char *p, unsigned pitch, unsigned x, unsigned y)
{
    return p[(size_t)y * pitch + (x & ~1u) * 2u + (x & 1u)];
}

static void set_luma(unsigned char *p, unsigned pitch, unsigned x, unsigned y, unsigned char v)
{
    p[(size_t)y * pitch + (x & ~1u) * 2u + (x & 1u)] = v;
}

static void set_pair(unsigned char *p, unsigned pitch, unsigned j, unsigned y,
                     unsigned char cb, unsigned char cr)
{
    p[(size_t)y * pitch + j * 4u + 2u] = cb;
    p[(size_t)y * pitch + j * 4u + 3u] = cr;
}

static unsigned lcg_state;
static unsigned char next_byte(void)
{
    lcg_state = lcg_state * 1664525u + 1013904223u;
    return (unsigned char)(lcg_state >> 24);
}

static void test_zero_angle(void)
{
    const unsigned w = 61, h = 43, pitch = 2 * w + 16;
    unsigned char *p = make_plane(h, pitch);
    lcg_state = 7;
    for (size_t i = 0; i < (size_t)pitch * h; ++i) p[i] = next_byte();
    unsigned char *copy = malloc((size_t)pitch * h);
    unsigned char *scratch = malloc(FM_PlaneRotate_scratchBytes(w, pitch, h));
    memcpy(copy, p, (size_t)pitch * h);
    FM_PlaneRotate_rotate422(p, w, h, pitch, 0, scratch, FM_PlaneRotate_scratchBytes(w, pitch, h), 0, 0);
    assert(!memcmp(p, copy, (size_t)pitch * h));
    /* Too-small scratch also leaves the plane untouched. */
    FM_PlaneRotate_rotate422(p, w, h, pitch, 20, scratch, FM_PlaneRotate_scratchBytes(w, pitch, h) - 1, 0, 0);
    assert(!memcmp(p, copy, (size_t)pitch * h));
    free(p); free(copy); free(scratch);
    printf("zero-angle: byte-identical (incl. odd width and pitch padding)\n");
}

static double centroid_y(const unsigned char *p, unsigned pitch, unsigned x0, unsigned x1, unsigned h)
{
    double sum = 0, wsum = 0;
    for (unsigned x = x0; x < x1; ++x)
        for (unsigned y = 0; y < h; ++y) {
            const double v = luma(p, pitch, x, y);
            sum += v * (double)y;
            wsum += v;
        }
    return wsum ? sum / wsum : -1;
}

static void test_line_angle(int half_degrees)
{
    const unsigned w = 480, h = 320, pitch = 2 * w;
    unsigned char *p = make_plane(h, pitch);
    const unsigned cy = h / 2;
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            set_luma(p, pitch, x, y, (y + 1 >= cy && y <= cy + 1) ? 255 : 0);
            if ((x & 1u) == 0) set_pair(p, pitch, x / 2, y, 128, 128);
        }
    unsigned char *scratch = malloc(FM_PlaneRotate_scratchBytes(w, pitch, h));
    FM_PlaneRotate_rotate422(p, w, h, pitch, half_degrees, scratch, FM_PlaneRotate_scratchBytes(w, pitch, h), 0, 0);
    const double y1 = centroid_y(p, pitch, w / 4, w / 4 + 16, h);
    const double y2 = centroid_y(p, pitch, 3 * w / 4 - 16, 3 * w / 4, h);
    const double slope = (y2 - y1) / (0.5 * (double)w - 16.0);
    const double expect = tan((double)half_degrees * 0.5 * 3.14159265358979 / 180.0);
    printf("line %+d half-deg: centroid slope %.5f expect %.5f (y1=%.2f y2=%.2f cy=%u)\n",
           half_degrees, slope, expect, y1, y2, cy);
    assert(fabs(slope - expect) < 0.02);
    const double yc = centroid_y(p, pitch, w / 2 - 8, w / 2 + 8, h);
    assert(fabs(yc - (double)cy) < 2.0);
    free(p); free(scratch);
}

static void fill_checker(unsigned char *p, unsigned pitch, unsigned w, unsigned h)
{
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            unsigned char v = (((x / 16) + (y / 16)) & 1u) ? 255 : 0;
            const int border = x < 2 || y < 2 || x + 2 >= w || y + 2 >= h;
            if (border) v = 90; /* edge frame: sentinel luma and chroma */
            set_luma(p, pitch, x, y, v);
            if ((x & 1u) == 0)
                set_pair(p, pitch, x / 2, y, border ? 90 : 128, border ? 90 : 128);
        }
}

/* The largest same-aspect rectangle inside the rotated frame, computed
 * here in double precision (the library rotation is what is under test;
 * the editor's own inscribed-rect geometry is checked in its p3 test). */
struct test_rect { unsigned x, y, w, h; };
static void inscribed_expect(unsigned w, unsigned h, int half, struct test_rect *r)
{
    const double a = fabs((double)half) * 0.5 * 3.14159265358979 / 180.0;
    const double s1 = (double)w / ((double)w * cos(a) + (double)h * sin(a));
    const double s2 = (double)h / ((double)w * sin(a) + (double)h * cos(a));
    const double sc = s1 < s2 ? s1 : s2;
    r->w = (unsigned)(sc * (double)w);
    r->h = (unsigned)(sc * (double)h);
    r->x = (w - r->w) / 2u;
    r->y = (h - r->h) / 2u;
}

static void test_inscribed_usage(int half_degrees)
{
    const unsigned w = 480, h = 320, pitch = 2 * w;
    unsigned char *p = make_plane(h, pitch);
    fill_checker(p, pitch, w, h);
    unsigned char *scratch = malloc(FM_PlaneRotate_scratchBytes(w, pitch, h));
    struct test_rect r;
    inscribed_expect(w, h, half_degrees, &r);
    FM_PlaneRotate_rotate422(p, w, h, pitch, half_degrees, scratch, FM_PlaneRotate_scratchBytes(w, pitch, h), 0, 0);
    const unsigned inset = 6;
    unsigned inside = 0, inside_edge = 0, corner = 0, corner_edge = 0;
    for (unsigned y = r.y + inset; y < r.y + r.h - inset; ++y)
        for (unsigned x = r.x + inset; x < r.x + r.w - inset; ++x) {
            ++inside;
            const unsigned v = p[(size_t)y * pitch + (x / 2) * 4u + 2u];
            if (v >= 85 && v <= 115) ++inside_edge;
        }
    for (unsigned y = 0; y < 12; ++y)
        for (unsigned x = 0; x < 12; ++x) {
            ++corner;
            const unsigned v = p[(size_t)y * pitch + (x / 2) * 4u + 2u];
            if (v >= 85 && v <= 115) ++corner_edge;
        }
    printf("inscribed %+d: rect x=%u y=%u w=%u h=%u edge-ish inside %u/%u corners %u/%u\n",
           half_degrees, r.x, r.y, r.w, r.h, inside_edge, inside, corner_edge, corner);
    assert(inside_edge * 500u < inside); /* < 0.2% of the kept rectangle is edge-chroma fill */
    assert(corner_edge * 2u > corner / 4u); /* corners do show the smeared edge */
    free(p); free(scratch);
}

static void test_chroma(int half_degrees)
{
    const unsigned w = 480, h = 320, pitch = 2 * w, pairs = w / 2;
    unsigned char *p = make_plane(h, pitch);
    for (unsigned y = 0; y < h; ++y)
        for (unsigned j = 0; j < pairs; ++j)
            set_pair(p, pitch, j, y, (unsigned char)(30 + j * 160 / pairs), 60);
    unsigned char *scratch = malloc(FM_PlaneRotate_scratchBytes(w, pitch, h));
    FM_PlaneRotate_rotate422(p, w, h, pitch, half_degrees, scratch, FM_PlaneRotate_scratchBytes(w, pitch, h), 0, 0);
    /* Uniform Cr survives exactly inside the inscribed rectangle. */
    struct test_rect r;
    inscribed_expect(w, h, half_degrees, &r);
    for (unsigned y = r.y + 8; y < r.y + r.h - 8; y += 17)
        for (unsigned x = r.x + 8; x < r.x + r.w - 8; x += 17)
            assert(p[(size_t)y * pitch + (x / 2) * 4u + 3u] == 60);
    /* Cb follows the gradient: compare against the inverse-rotated source x. */
    const double a = (double)half_degrees * 0.5 * 3.14159265358979 / 180.0;
    const double cs = cos(a), sn = sin(a);
    const double cx = ((double)w - 1) / 2, cy = ((double)h - 1) / 2;
    double worst = 0;
    for (unsigned y = r.y + 12; y < r.y + r.h - 12; y += 23)
        for (unsigned x = r.x + 12; x < r.x + r.w - 12; x += 23) {
            const double dx = (double)x - cx, dy = (double)y - cy;
            const double sx = cs * dx + sn * dy + cx; /* inverse of the clockwise rotation */
            const double expect = 30.0 + (sx / 2) * 160.0 / pairs;
            const double got = p[(size_t)y * pitch + (x / 2) * 4u + 2u];
            if (fabs(got - expect) > worst) worst = fabs(got - expect);
        }
    printf("chroma %+d: worst Cb error vs inverse-rotated gradient %.1f\n", half_degrees, worst);
    assert(worst < 8.0);
    free(p); free(scratch);
}

static int yield_calls;
static void count_yield(void *ctx) { (void)ctx; ++yield_calls; }

static void test_yield_callback(void)
{
    const unsigned w = 480, h = 320, pitch = 2 * w;
    unsigned char *p = make_plane(h, pitch);
    fill_checker(p, pitch, w, h);
    unsigned char *scratch = malloc(FM_PlaneRotate_scratchBytes(w, pitch, h));
    yield_calls = 0;
    FM_PlaneRotate_rotate422(p, w, h, pitch, 20, scratch, FM_PlaneRotate_scratchBytes(w, pitch, h),
                             count_yield, 0);
    printf("yield callback: %d calls\n", yield_calls);
    assert(yield_calls > 0);
    free(p); free(scratch);
}


/* FROZEN REFERENCE: the three-shear implementation as it was before it was
 * optimized, with every helper renamed. The equivalence check below requires
 * the production rotate422 to produce the same bytes for every input. */
enum { REF_Q16 = 65536, REF_MAX_HALF_DEG = 30 };
static const uint16_t REF_SIN_Q16[REF_MAX_HALF_DEG + 1] = {
    0, 572, 1144, 1716, 2287, 2859, 3430, 4001, 4572, 5142, 5712,
    6281, 6850, 7419, 7987, 8554, 9121, 9687, 10252, 10817, 11380, 11943,
    12505, 13066, 13626, 14185, 14742, 15299, 15855, 16409, 16962
};
static const uint16_t REF_TAN_HALF_Q16[REF_MAX_HALF_DEG + 1] = {
    0, 286, 572, 858, 1144, 1430, 1716, 2002, 2289, 2575, 2861,
    3148, 3435, 3721, 4008, 4295, 4583, 4870, 5158, 5446, 5734, 6022,
    6310, 6599, 6888, 7177, 7467, 7757, 8047, 8337, 8628
};
static int ref_clamp_angle(int half_degrees)
{
    if (half_degrees > REF_MAX_HALF_DEG) return REF_MAX_HALF_DEG;
    if (half_degrees < -REF_MAX_HALF_DEG) return -REF_MAX_HALF_DEG;
    return half_degrees;
}
static size_t ref_scratch_bytes(unsigned width, unsigned pitch_bytes, unsigned height)
{
    const size_t row = pitch_bytes > 2u * width + 1u ? pitch_bytes : 2u * width + 1u;
    return row + (size_t)height;
}
static void ref_write_shifted(unsigned char *dst, unsigned step_even, unsigned step_odd,
                              const unsigned char *samples, unsigned count, int64_t shift_q16)
{
    const int64_t neg = -shift_q16;
    const int off = (int)(neg >> 16);
    const unsigned int frac = (unsigned int)(neg & 0xffff);
    int i0 = off < 0 ? -off : 0;
    int i1 = (int)count - 1 - off;
    if (i0 > (int)count) i0 = (int)count;
    if (i1 > (int)count) i1 = (int)count;
    if (i1 < i0) i1 = i0;
    for (int i = 0; i < i0; ++i) {
        *dst = samples[0];
        dst += (i & 1) ? step_odd : step_even;
    }
    const unsigned char *sp = samples + i0 + off;
    for (int i = i0; i < i1; ++i) {
        *dst = (unsigned char)(sp[0] + ((((int)sp[1] - (int)sp[0]) * (int)frac + REF_Q16 / 2) >> 16));
        ++sp;
        dst += (i & 1) ? step_odd : step_even;
    }
    for (int i = i1; i < (int)count; ++i) {
        *dst = samples[count - 1];
        dst += (i & 1) ? step_odd : step_even;
    }
}
static void ref_shear_rows(unsigned char *plane, unsigned width, unsigned height, unsigned pitch,
                           int32_t tan_q16, unsigned char *rowbuf)
{
    const unsigned pairs = (width + 1u) / 2u;
    unsigned char *const lum = rowbuf;
    unsigned char *const cb = rowbuf + width;
    unsigned char *const cr = cb + pairs;
    for (unsigned y = 0; y < height; ++y) {
        const int64_t shift_q16 = -(int64_t)tan_q16 * ((int64_t)(2u * y) + 1 - (int64_t)height) / 2;
        if (!shift_q16) continue;
        unsigned char *row = plane + (size_t)y * pitch;
        const unsigned char *src = row;
        for (unsigned j = 0; j < pairs; ++j, src += 4) {
            uint32_t w;
            memcpy(&w, src, 4u);
            lum[2u * j] = (unsigned char)w;
            if (2u * j + 1u < width) lum[2u * j + 1u] = (unsigned char)(w >> 8);
            cb[j] = (unsigned char)(w >> 16);
            cr[j] = (unsigned char)(w >> 24);
        }
        ref_write_shifted(row, 1, 3, lum, width, shift_q16);
        ref_write_shifted(row + 2, 4, 4, cb, pairs, shift_q16 / 2);
        ref_write_shifted(row + 3, 4, 4, cr, pairs, shift_q16 / 2);
    }
}
static void ref_shear_columns(unsigned char *plane, unsigned width, unsigned height, unsigned pitch,
                              int32_t sin_q16, unsigned char *colbuf)
{
    for (unsigned bc = 0; bc < 2u * width; ++bc) {
        const int64_t unit = (bc & 3u) < 2u ? (int64_t)(2u * (((bc & ~3u) >> 1) + (bc & 1u))) + 1 - (int64_t)width
                                           : (int64_t)(bc & ~3u) + 2 - (int64_t)width;
        const int64_t shift_q16 = (int64_t)sin_q16 * unit / 2;
        if (!shift_q16) continue;
        const unsigned char *src = plane + bc;
        unsigned char *cp = colbuf;
        for (unsigned y = 0; y < height; ++y, ++cp, src += pitch) *cp = *src;
        ref_write_shifted(plane + bc, pitch, pitch, colbuf, height, shift_q16);
    }
}
static void ref_rotate422(unsigned char *plane, unsigned width, unsigned height,
                          unsigned pitch_bytes, int angle_half_degrees, void *scratch, size_t scratch_bytes)
{
    const int half = ref_clamp_angle(angle_half_degrees);
    if (!plane || !scratch || !width || !height || pitch_bytes < width * 2u || !half) return;
    if (scratch_bytes < ref_scratch_bytes(width, pitch_bytes, height)) return;
    const unsigned mag = (unsigned)(half > 0 ? half : -half);
    const int32_t sin_q16 = half > 0 ? (int32_t)REF_SIN_Q16[mag] : -(int32_t)REF_SIN_Q16[mag];
    const int32_t tan_q16 = half > 0 ? (int32_t)REF_TAN_HALF_Q16[mag] : -(int32_t)REF_TAN_HALF_Q16[mag];
    unsigned char *base = (unsigned char *)scratch;
    const size_t row_bytes = pitch_bytes > 2u * width + 1u ? pitch_bytes : 2u * width + 1u;
    unsigned char *colbuf = base + row_bytes;
    ref_shear_rows(plane, width, height, pitch_bytes, tan_q16, base);
    ref_shear_columns(plane, width, height, pitch_bytes, sin_q16, colbuf);
    ref_shear_rows(plane, width, height, pitch_bytes, tan_q16, base);
}

/* Every angle -30..30 half-degrees, odd and even widths, pitch equal to and
 * greater than 2*width (odd pitches too), and heights crossing the tiled
 * column bands: the whole plane must be byte-identical to the reference. */
static void test_rotate_equivalence(void)
{
    static const struct { unsigned w, h, pitch; } cfgs[] = {
        {64, 40, 128}, {64, 40, 130}, {63, 41, 128}, {63, 41, 142},
        {40, 33, 80}, {40, 33, 86}, {40, 33, 85}, {65, 33, 137},
        {100, 130, 200}, {100, 129, 203}, {10, 257, 24}, {3, 2, 14},
        {1, 4, 4}, {1, 1, 4}, {127, 17, 256}, {129, 5, 260},
    };
    for (unsigned ci = 0; ci < sizeof cfgs / sizeof cfgs[0]; ++ci) {
        const unsigned w = cfgs[ci].w, h = cfgs[ci].h, pitch = cfgs[ci].pitch;
        const size_t bytes = (size_t)pitch * h;
        unsigned char *base = malloc(bytes), *ref = malloc(bytes), *got = malloc(bytes);
        assert(base && ref && got);
        lcg_state = 1000u + ci;
        for (size_t i = 0; i < bytes; ++i) base[i] = next_byte();
        const size_t ref_sb = ref_scratch_bytes(w, pitch, h);
        void *ref_scratch = malloc(ref_sb);
        const size_t got_sb = FM_PlaneRotate_scratchBytes(w, pitch, h);
        void *got_scratch = malloc(got_sb);
        assert(ref_scratch && got_scratch);
        for (int half = -30; half <= 30; ++half) {
            memcpy(ref, base, bytes);
            memcpy(got, base, bytes);
            ref_rotate422(ref, w, h, pitch, half, ref_scratch, ref_sb);
            FM_PlaneRotate_rotate422(got, w, h, pitch, half, got_scratch, got_sb, 0, 0);
            if (memcmp(ref, got, bytes)) {
                for (size_t i = 0; i < bytes; ++i)
                    if (ref[i] != got[i]) {
                        fprintf(stderr, "equivalence cfg %u w=%u h=%u pitch=%u half=%d: byte %zu is %02x, expected %02x\n",
                                ci, w, h, pitch, half, i, got[i], ref[i]);
                        break;
                    }
                assert(!memcmp(ref, got, bytes));
            }
        }
        free(ref_scratch); free(got_scratch); free(base); free(ref); free(got);
    }
    printf("equivalence: all angles/half-degrees, widths, pitches and heights byte-identical\n");
}

int main(void)
{
    test_rotate_equivalence();
    test_zero_angle();
    test_yield_callback();
    test_line_angle(10);  /* +5 degrees */
    test_line_angle(-10); /* -5 degrees */
    test_line_angle(20);  /* +10 degrees */
    test_line_angle(30);  /* +15 degrees, the editor's limit */
    test_line_angle(-30);
    test_inscribed_usage(20);
    test_inscribed_usage(-20);
    test_inscribed_usage(30);
    test_inscribed_usage(-30);
    test_chroma(20);
    test_chroma(-30);
    printf("plane-rotate: all checks passed\n");
    return 0;
}
