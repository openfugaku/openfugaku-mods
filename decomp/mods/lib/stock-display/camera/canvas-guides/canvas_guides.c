/* The added guides drawn with stock's canvas packets, for the bodies whose display takes them:
 * the golden ratio's four lines, the golden spiral in each corner and dynamic symmetry. */
#include "../../include/fm_stock_display_framing.h"
#include "../../include/fm_stock_display_packet.h"
#include "fm_canvas_guides.h"
#include "api.h"
#include "x70_bitmaps.h"
#include "ui/render/ov48b_state.h"
#include <stdint.h>
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_bottom_left_landscape;
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_bottom_left_portrait;
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_bottom_right_landscape;
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_bottom_right_portrait;
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_top_left_landscape;
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_top_left_portrait;
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_top_right_landscape;
extern const struct x70_bitmap_resource FM_CanvasGuides_spiral_top_right_portrait;
#if FM_STOCK_DISPLAY_PACKET_TYPE_WORD
struct guide_packet {
    unsigned int type, id, value, style;
    short x,y;
    unsigned short first,second,width,height;
    unsigned int reserved[8],attribute,color,tail[6];
};
#else
/* X30-layout packet (X30, X100T): no type word, kind +4, attribute +0x38. */
struct guide_packet {
    unsigned int id, style, value;
    short x,y;
    unsigned short first,second,width,height;
    unsigned int reserved[8],attribute,color,tail[12];
};
typedef char guide_packet_attribute[__builtin_offsetof(struct guide_packet, attribute)==0x38 ? 1:-1];
#endif
typedef char guide_packet_size[sizeof(struct guide_packet)==FM_STOCK_DISPLAY_PACKET_BYTES ? 1:-1];
static void canvas(int portrait,unsigned int resource,int x,int y,int width,int height,
                   unsigned short first,unsigned short second)
{
    struct guide_packet packet = {
        .id=resource, .style=5,
        .x=portrait?y:x, .y=portrait?x:y,
        .width=portrait?height:width, .height=portrait?width:height,
        .first=first,.second=second,.attribute=0x12,.color=50
    };
    overlay_draw_canvas_packet(&packet);
}
static void spiral(const struct x70_frame_rectangle *frame,int portrait,int wide,
                   unsigned short first,unsigned short second,unsigned int position)
{
    static const unsigned int landscape[] = {
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_bottom_left_landscape),
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_bottom_right_landscape),
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_top_left_landscape),
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_top_right_landscape)
    };
    static const unsigned int portrait_resources[] = {
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_bottom_left_portrait),
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_bottom_right_portrait),
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_top_left_portrait),
        X70_RESOURCE_ID(FM_CanvasGuides_spiral_top_right_portrait)
    };
    unsigned int left=frame->left;
    unsigned int top=frame->top;
    unsigned int width=frame->width;
    unsigned int height=frame->height;
    unsigned int spiral_width,spiral_height;
    unsigned int physical_width = wide ? width : (width*9+4)/8;
    unsigned int resource;
    if (position >= 4) return;
    /* LCD geometry is logical 640x480 and stretches horizontally to 720.
     * Fit the golden rectangle in physical pixels before converting X back. */
    if ((unsigned long long)physical_width*1000000 >= (unsigned long long)height*1618034) {
        spiral_height=height;
        spiral_width=(height*1618034+500000)/1000000;
        if (!wide) spiral_width=(spiral_width*8+4)/9;
    } else {
        spiral_width=width;
        spiral_height=(physical_width*1000000+809017)/1618034;
    }
    resource=portrait?portrait_resources[position]:landscape[position];
    canvas(portrait,resource,left+(width-spiral_width)/2,top+(height-spiral_height)/2,
           spiral_width,spiral_height,first,second);
}
/* Dynamic symmetry: both diagonals, the four reciprocals (from each corner,
 * the line perpendicular to the diagonal that misses that corner), vertical
 * and horizontal lines through the four "eyes" where a reciprocal meets a
 * diagonal at a right angle, and a dot on each eye. Right angles hold on the
 * panel, so geometry is solved in physical pixels (logical X is stretched
 * 9/8 on the LCD) and X is converted back. Unlike the spiral, the guide spans
 * the whole frame of any aspect: one vector is built for the frame and drawn
 * unscaled, which keeps its stroke and dots uniform. */
#define SYMMETRY_LINES 10
#define SYMMETRY_EYES 4
#define SYMMETRY_DOT_RADIUS 5.0f /* F32_FIVE in symmetry_build */
#define SYMMETRY_DOT_SEGMENTS 6 /* MOVE, four CUBIC quarter arcs, CLOSE */
#define SYMMETRY_DOT_POINTS (2 + 4 * 6)
struct symmetry_vector {
    unsigned int header[14];
    unsigned int paint[9];
    unsigned int line_path[13];
    unsigned char line_segments[2 * SYMMETRY_LINES], line_padding[4];
    unsigned int line_points[SYMMETRY_LINES * 4];      /* binary32 bits */
    unsigned int dot_path[13];
    unsigned char dot_segments[SYMMETRY_EYES * SYMMETRY_DOT_SEGMENTS], dot_padding[4];
    unsigned int dot_points[SYMMETRY_EYES * SYMMETRY_DOT_POINTS];
};
typedef char symmetry_vector_size[sizeof(struct symmetry_vector) ==
    56 + 36 + 52 + 24 + 160 + 52 + 28 + 416 ? 1 : -1];
/* One vector per layout (landscape, portrait, wide): a layout's queued
 * object never sees another layout's geometry. */
static struct symmetry_vector symmetry[3] __attribute__((aligned(4)));
struct x70_bitmap_resource FM_CanvasGuides_symmetry[3] __attribute__((aligned(4))) = {
    {X70_BITMAP_RESOURCE_MAGIC, 1, 1, (const unsigned char *)&symmetry[0], sizeof symmetry[0], 0},
    {X70_BITMAP_RESOURCE_MAGIC, 1, 1, (const unsigned char *)&symmetry[1], sizeof symmetry[1], 0},
    {X70_BITMAP_RESOURCE_MAGIC, 1, 1, (const unsigned char *)&symmetry[2], sizeof symmetry[2], 0},
};
static int symmetry_frames[3][4];
static void scalar(unsigned int *word, float value)
{
    union { float value; unsigned int word; } bits;
    bits.value = value; *word = bits.word;
}
static void path_header(unsigned int *path, unsigned int flags, unsigned int segments, unsigned int points)
{
    path[0] = flags; path[2] = 1; path[5] = 0x29a;
    path[6] = 0x1900; path[7] = 0x1801; path[8] = 0x1701;
    scalar(&path[9], 1.5f); scalar(&path[10], 10);
    path[11] = segments; path[12] = points;
}
/* The guide's binary32 geometry, f32 holding the IEEE-754 bits. On the X-Processor Pro the draw hooks
 * are stock OSD view functions, so no mod code there may assume saved VFP state (platform rule 20): its
 * helpers are integer code that rounds to nearest even exactly as the float build did, including the
 * multiply-add it fused (vfma: cx + radius * arc). Values are finite. The larger helpers stay out of
 * line (size). */
typedef unsigned int f32;
#define F32_SIGN 0x80000000u
#define F32_FIVE 0x40a00000u          /* SYMMETRY_DOT_RADIUS */
#define F32_EIGHT 0x41000000u
#define F32_NINE 0x41100000u
#ifdef XPP_TARGET
static int f32_length(unsigned long long v)
{
    unsigned int high = (unsigned int)(v >> 32), low = (unsigned int)v;
    return high ? 64 - __builtin_clz(high) : low ? 32 - __builtin_clz(low) : 0;
}
/* (m + e) * 2^exponent rounded; 0 <= e < 1, e != 0 only when sticky (then m >= 2^26). */
__attribute__((noinline)) static f32 f32_pack(unsigned int sign, unsigned long long m, int exponent, int sticky)
{
    int n = f32_length(m), shift = 0, biased, half;
    unsigned long long q, rest;
    if (!m) return sign;
    if (n > 24) shift = n - 24; else { m <<= 24 - n; exponent -= 24 - n; }
    biased = exponent + shift + 150;
    if (biased >= 255) return sign | 0x7f800000u;
    if (biased < 1) { shift += 1 - biased; biased = 1; }
    if (shift >= 64) { q = 0; half = 0; rest = 1; }
    else if (shift) { half = (int)(m >> (shift - 1) & 1); rest = (shift > 1 ? m << (65 - shift) : 0) | (unsigned long long)sticky; q = m >> shift; }
    else { q = m; half = 0; rest = (unsigned long long)sticky; }
    if (half && (rest || (q & 1))) q++;
    return sign + ((unsigned int)(biased - 1) << 23) + (unsigned int)q;
}
static unsigned int f32_significand(f32 v, int *exponent)
{
    unsigned int field = v >> 23 & 255, fraction = v & 0x7fffffu;
    *exponent = field ? (int)field - 150 : -149;
    return field ? fraction | 0x800000u : fraction;
}
static f32 f32_from(unsigned int n) { return f32_pack(0, n, 0, 0); }
static f32 f32_mul(f32 a, f32 b)
{
    int ea, eb; unsigned int ma = f32_significand(a, &ea), mb = f32_significand(b, &eb);
    return f32_pack((a ^ b) & F32_SIGN, (unsigned long long)ma * mb, ea + eb, 0);
}
static f32 f32_div(f32 a, f32 b)
{
    int ea, eb, shift = 0, i; unsigned int ma = f32_significand(a, &ea), mb = f32_significand(b, &eb);
    unsigned long long q = 0, r = ma;
    if (!mb) return ((a ^ b) & F32_SIGN) | (ma ? 0x7f800000u : 0x7fc00000u);
    if (!ma) return (a ^ b) & F32_SIGN;
    while (r < mb) { r <<= 1; shift++; }
    for (i = 0; i < 42; i++) { q <<= 1; if (r >= mb) { r -= mb; q |= 1; } r <<= 1; }
    return f32_pack((a ^ b) & F32_SIGN, q, ea - eb - shift - 41, r != 0);
}
/* Exact signed sum of two exact terms (m < 2^48), rounded once. Both are aligned to bit 61, so
 * a significand keeps 14 zero bits below it: the smaller term loses bits (sticky) only when it is
 * more than 13 places down, and then the difference still has more than 26 bits. */
__attribute__((noinline)) static f32 f32_sum(unsigned int sa, unsigned long long ma, int ea, unsigned int sb, unsigned long long mb, int eb)
{
    unsigned long long t; int n, d, sticky = 0; unsigned int ts;
    if (!ma) return mb ? sb | f32_pack(0, mb, eb, 0) : (sa & sb);
    if (!mb) return sa | f32_pack(0, ma, ea, 0);
    n = 62 - f32_length(ma); ma <<= n; ea -= n;
    n = 62 - f32_length(mb); mb <<= n; eb -= n;
    if (ea < eb || (ea == eb && ma < mb)) { t = ma; ma = mb; mb = t; d = ea; ea = eb; eb = d; ts = sa; sa = sb; sb = ts; }
    d = ea - eb;
    if (d >= 64) { sticky = 1; mb = 0; }
    else if (d) { sticky = (mb << (64 - d)) != 0; mb >>= d; }
    if (sa == sb) return sa | f32_pack(0, ma + mb, ea, sticky);
    if (ma == mb && !sticky) return 0;
    return sa | f32_pack(0, ma - mb - (unsigned long long)sticky, ea, sticky);
}
static f32 f32_add(f32 a, f32 b)
{
    int ea, eb; unsigned int ma = f32_significand(a, &ea), mb = f32_significand(b, &eb);
    return f32_sum(a & F32_SIGN, ma, ea, b & F32_SIGN, mb, eb);
}
static f32 f32_sub(f32 a, f32 b) { return f32_add(a, b ^ F32_SIGN); }
__attribute__((noinline)) static f32 f32_madd(f32 a, f32 b, f32 c)      /* a * b + c */
{
    int ea, eb, ec; unsigned int ma, mb, mc;
    ma = f32_significand(a, &ea); mb = f32_significand(b, &eb); mc = f32_significand(c, &ec);
    return f32_sum((a ^ b) & F32_SIGN, (unsigned long long)ma * mb, ea + eb, c & F32_SIGN, mc, ec);
}
#else
/* Elsewhere the mod code owns the VFP: the same binary32 operations as native float instructions. */
static float f32_float(f32 v) { float f; __builtin_memcpy(&f, &v, 4); return f; }
static f32 f32_bits(float f) { f32 v; __builtin_memcpy(&v, &f, 4); return v; }
static f32 f32_from(unsigned int n) { return f32_bits((float)n); }
static f32 f32_mul(f32 a, f32 b) { return f32_bits(f32_float(a) * f32_float(b)); }
static f32 f32_div(f32 a, f32 b) { return f32_bits(f32_float(a) / f32_float(b)); }
static f32 f32_add(f32 a, f32 b) { return f32_bits(f32_float(a) + f32_float(b)); }
static f32 f32_sub(f32 a, f32 b) { return f32_bits(f32_float(a) - f32_float(b)); }
static f32 f32_madd(f32 a, f32 b, f32 c) { return f32_add(f32_mul(a, b), c); }   /* a * b + c, product rounded */
#endif
/* Physical frame point to stored GVFF coordinates: logical X, y up from
 * the top edge, transposed for the portrait canvas. */
__attribute__((noinline)) static void store(f32 *out, f32 x, f32 y, int portrait, int wide)
{
    if (!wide) x = f32_div(f32_mul(x, F32_EIGHT), F32_NINE);    /* x * 8 / 9 */
    out[0] = portrait ? y : x;
    out[1] = (portrait ? x : y) ^ F32_SIGN;
}
static void symmetry_build(struct symmetry_vector *vector, struct x70_bitmap_resource *resource,
                           unsigned int width, unsigned int height, int portrait, int wide)
{
    /* w = wide ? width : width * 9 / 8; h = height */
    f32 w = wide ? f32_from(width) : f32_div(f32_mul(f32_from(width), F32_NINE), F32_EIGHT), h = f32_from(height);
    f32 ww = f32_mul(w, w), hh = f32_mul(h, h), diagonal = f32_add(ww, hh), near_x, near_y, far_x, far_y, eye_x[2], eye_y[2];
    unsigned int i, j, display_width = portrait ? height : width, display_height = portrait ? width : height;
    /* A reciprocal from a corner meets the long side opposite that corner (w, h >= 0: bits order). */
    near_x = w >= h ? f32_div(hh, w) : w;
    near_y = w >= h ? h : f32_div(ww, h);
    far_x = f32_sub(w, near_x); far_y = f32_sub(h, near_y);
    /* Each eye is a corner's foot on the other diagonal: w*h*h / diagonal, h*h*h / diagonal. */
    eye_x[0] = f32_div(f32_mul(f32_mul(w, h), h), diagonal); eye_x[1] = f32_sub(w, eye_x[0]);
    eye_y[0] = f32_div(f32_mul(hh, h), diagonal); eye_y[1] = f32_sub(h, eye_y[0]);
    f32 lines[SYMMETRY_LINES][4] = {
        {0, 0, w, h}, {w, 0, 0, h},
        {0, 0, near_x, near_y}, {w, 0, far_x, near_y},
        {0, h, near_x, far_y}, {w, h, far_x, far_y},
        {eye_x[0], 0, eye_x[0], h}, {eye_x[1], 0, eye_x[1], h},
        {0, eye_y[0], w, eye_y[0]}, {0, eye_y[1], w, eye_y[1]},
    };
    /* Unit circle as four cubic quarter arcs, counterclockwise from +X (.5522848f). */
#define K 0x3f0d6289u
#define ONE 0x3f800000u
    static const f32 arc[4][6] = {
        {ONE, K, K, ONE, 0, ONE}, {K | F32_SIGN, ONE, ONE | F32_SIGN, K, ONE | F32_SIGN, 0},
        {ONE | F32_SIGN, K | F32_SIGN, K | F32_SIGN, ONE | F32_SIGN, 0, ONE | F32_SIGN}, {K, ONE | F32_SIGN, ONE, K | F32_SIGN, ONE, 0},
    };
#undef K
#undef ONE
    app_copy_bytes(vector->header, "GVFF", 4);
    vector->header[2] = (1u << 16) | 2;
    vector->header[4] = 56;
    vector->header[5] = 2; vector->header[6] = 1;
    vector->header[8] = 0x29a;
    vector->header[12] = f32_from(display_width);
    vector->header[13] = f32_from(display_height) ^ F32_SIGN;
    /* Solid primary-palette black; the packet supplies the guide opacity. */
    vector->paint[1] = 0x1b00;
    scalar(&vector->paint[5], 1);
    path_header(vector->line_path, 1, sizeof vector->line_segments, sizeof vector->line_points);
    for (i = 0; i < SYMMETRY_LINES; ++i) {
        vector->line_segments[2 * i] = 2; vector->line_segments[2 * i + 1] = 4;
        store(&vector->line_points[4 * i], lines[i][0], lines[i][1], portrait, wide);
        store(&vector->line_points[4 * i + 2], lines[i][2], lines[i][3], portrait, wide);
    }
    path_header(vector->dot_path, 2, sizeof vector->dot_segments, sizeof vector->dot_points);
    for (i = 0; i < SYMMETRY_EYES; ++i) {
        f32 cx = eye_x[i & 1], cy = eye_y[i >> 1], *out = &vector->dot_points[i * SYMMETRY_DOT_POINTS];
        unsigned char *segment = &vector->dot_segments[i * SYMMETRY_DOT_SEGMENTS];
        segment[0] = 2;
        store(out, f32_add(cx, F32_FIVE), cy, portrait, wide);
        for (j = 0; j < 4; ++j) {   /* (cx, cy) + SYMMETRY_DOT_RADIUS * arc */
            segment[1 + j] = 12;
            store(out + 2 + 6 * j, f32_madd(F32_FIVE, arc[j][0], cx), f32_madd(F32_FIVE, arc[j][1], cy), portrait, wide);
            store(out + 4 + 6 * j, f32_madd(F32_FIVE, arc[j][2], cx), f32_madd(F32_FIVE, arc[j][3], cy), portrait, wide);
            store(out + 6 + 6 * j, f32_madd(F32_FIVE, arc[j][4], cx), f32_madd(F32_FIVE, arc[j][5], cy), portrait, wide);
        }
        segment[5] = 0;
    }
    resource->width = (unsigned short)display_width;
    resource->height = (unsigned short)display_height;
}
static void dynamic_symmetry(const struct x70_frame_rectangle *frame, int portrait, int wide,
                             unsigned short first, unsigned short second)
{
    unsigned int layout = portrait ? 1 : wide ? 2 : 0;
    int *key = symmetry_frames[layout], reuse, changed;
    changed = key[0] != frame->left || key[1] != frame->top ||
        key[2] != frame->width || key[3] != frame->height;
    if (changed) {
        symmetry_build(&symmetry[layout], &FM_CanvasGuides_symmetry[layout],
                       frame->width, frame->height, portrait, wide);
        key[0] = frame->left; key[1] = frame->top;
        key[2] = frame->width; key[3] = frame->height;
    }
    /* The resource id stays fixed while its geometry changes. Stock's cached
     * vector object for an unchanged origin must not keep the old lines. */
    reuse = ov48b_palette.reuse_disabled;
    if (changed) ov48b_palette.reuse_disabled = 1;
    canvas(portrait, X70_RESOURCE_ID(FM_CanvasGuides_symmetry[layout]), frame->left, frame->top,
           frame->width, frame->height, first, second);
    ov48b_palette.reuse_disabled = reuse;
}
void FM_CanvasGuides_draw(int guide, const struct x70_frame_rectangle *frame, int portrait, int wide,
                          unsigned int fill, unsigned short first, unsigned short second)
{
    const int x = (frame->width * 381966 + 500000) / 1000000;
    const int y = (frame->height * 381966 + 500000) / 1000000;
    if (guide == FM_STOCK_DISPLAY_GUIDE_DYNAMIC_SYMMETRY) {
        dynamic_symmetry(frame, portrait, wide, first, second);
        return;
    }
    if (guide != FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO) {
        spiral(frame, portrait, wide, first, second,
               (unsigned int)(guide - FM_STOCK_DISPLAY_GUIDE_SPIRAL_BOTTOM_LEFT));
        return;
    }
    canvas(portrait, fill, frame->left, frame->top + y, frame->width, 2, first, second);
    canvas(portrait, fill, frame->left, frame->top + frame->height - y - 2, frame->width, 2, first, second);
    canvas(portrait, fill, frame->left + x, frame->top, 2, frame->height, first, second);
    canvas(portrait, fill, frame->left + frame->width - x - 2, frame->top, 2, frame->height, first, second);
}
