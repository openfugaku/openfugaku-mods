/* Bright frame lines in the optical viewfinder for lenses wider than its frame display, on the X-Pro3 2.00
 * (README.md, "X-Pro3 2.00"). Addresses below are the X-Pro3's.
 *
 * The finder draws its frames on the 1280 x 960 finder layer, and the layer ends at the 23 mm lens's 3:2 frame (an
 * outline drawn at the layer's edges sat on the 23 mm frame lines, SD card boot 2026-12-02). For a shorter focal
 * length stock shows four corner marks instead of a frame (manual p.46). The frame itself is still computed for the
 * real focal length: the OVF frame draw 0x3592844 asks the frame layer 0x358b014 for it (left, top, centre x,
 * centre y, right, bottom in layer pixels, at fp - 0x4c), and the layer answers 2, "too wide" (0x3582ac0: 10 x the
 * focal length under the camera's limit, config 0x43e4 or 0x43e0), with the frame unchanged. Two compares then send
 * the 2 to the corner marks (bright_frame_corner_marks, 0x3592ea8):
 *   - bright_frame_wide_site 0x3592b30: one frame, from the lens's own data (stock logs the byte it branches on,
 *     [[0x18705cc] + 0x98fd], as INFO boLensExecution: a lens with contacts);
 *   - bright_frame_wide_pair_site 0x3592a34, when that byte is 0: the frame computed from the focal length alone
 *     (fp - 0x4c) and a second frame (fp - 0x64) that stock draws first, in its own colour and width.
 *
 * A ratio can bring some of the frame's sides inside the layer: one that crops the height (16:9, and the added
 * 2.35:1, 21:9, 65:24, 17:6; bright_frame.c shortens the frame for them) its top and bottom (an 18 mm frame at 65:24
 * is as tall as a 32 mm lens's 3:2 frame), one that crops the width (1:1 and the added narrow ratios) its left and
 * right (18 mm at 1:1, X-Pro3 2026-12-10: left 100, right 1181 of limits 4..1274). Focusing close moves the frame
 * down and to the right (parallax) and shrinks it, so more sides come inside. When at least one side lies inside
 * the limits stock clamps a frame to, the hook draws the frame instead of the corner marks, each side on its own:
 *   - every side inside: the whole frame, as stock draws one;
 *   - otherwise each side inside as a line across the frame's part on the layer: from the side it meets when that
 *     one is inside too (a square corner), else from the layer's edge. At each line end that reaches the edge,
 *     stock's corner mark for that corner (an arrow into a corner, 40 x 48 with the art 2 pixels in from the corner
 *     it points to) sits inside the frame, its box flush with the line's end (where stock places the marks, at the
 *     layer's edge) and the art half a line width from the line: the picture goes on past that end. No marks when
 *     they would not all fit in the frame's part without overlapping.
 * The second frame gets the lines only. The drawing is stock's own path for a frame (0x3592b38..0x3592d14
 * and, for the second frame, 0x3592a3c..0x3592af0): the colour from bright_frame_colors (entry 0x63 when the style
 * byte stock keeps in r6 is 1, else 7; entry 4 for the second frame) through bright_frame_color, which applies the
 * finder's frame brightness, the width 4 (second frame 2) through bright_frame_line_width, the limits and the width
 * scaled by the layer over the plane size, plane 0xef. A line is a rectangle object whose outline fills it, the
 * shape the ovf-rangefinder lab drew its digits with on the camera. The marks are drawn as stock's corner-mark block
 * draws them (0x3592ea8..0x3592f80). A frame with no side inside keeps stock's corner marks at the layer's corners.
 *
 * Both sites are mid-function long branches; each thunk redoes `cmp r4, #2` and goes on at the site + 8 for any
 * other answer, at bright_frame_draw_end (0x3592d18, where stock lands after drawing a frame) once the hook has drawn,
 * or at the corner marks. */
#include "x70mod.h"

#include "fm_hook.h"

/* Target symbols, stock's own calls in the frame draw; all lie out of branch reach of the mod region. */
#define FAR __attribute__((long_call))
extern void bright_frame_color(unsigned int kind, unsigned char *rgb, unsigned char *opacity) FAR;
extern void bright_frame_line_width(unsigned int kind, unsigned char *width) FAR;
extern const unsigned char bright_frame_colors[];
extern int osd_layer_width(void) FAR;
extern int osd_layer_height(void) FAR;
extern unsigned int osd_plane_width(void) FAR;  /* single float bits */
extern unsigned int osd_plane_height(void) FAR; /* single float bits */
extern void osd_plane_select(unsigned int plane) FAR;
extern void osd_plane_release(void) FAR;
extern void osd_frame_rect(unsigned int kind, int x0, int y0, int x1, int y1, unsigned int width,
                           const unsigned char *rgb, unsigned int opacity, unsigned int tag) FAR;
extern void osd_object_tag_set(unsigned int tag) FAR;
extern void osd_draw_style_set(unsigned int style) FAR;
extern unsigned int icon_width(unsigned int id) FAR;
extern unsigned int icon_height(unsigned int id) FAR;
extern void osd_icon_draw(int x, int y, unsigned int id) FAR;

enum {
    FRAME_OFFSET = 0x4c, SECOND_OFFSET = 0x64,            /* the frames below the draw function's fp */
    LEFT = 0, TOP = 1, RIGHT = 4, BOTTOM = 5,
    COLOR_FRAME = 7, COLOR_FRAME_STYLE_1 = 0x63, COLOR_SECOND = 4, FRAME_WIDTH = 4, SECOND_WIDTH = 2,
    KIND_FRAME = 0, KIND_SECOND = 1, TAG_FRAME = 0x11, TAG_SECOND = 0x12,
    FINDER_PLANE = 0xef, RECT_OBJECT = 1, OPAQUE = 0xff,
    LIMIT_X = 639, LIMIT_Y = 479,                          /* stock's limits before scaling (0x3592ba0, 0x3592be4) */
    MARK_STYLE = 0x40, MARK_INSET = 2                      /* 0x3592eb8; the art's distance from its corner */
};
/* Stock's corner marks (ICO_OVF14LENS_*), by the corner their art points to and stock places them in. */
#define MARK_LEFT_TOP 0xff000b12u
#define MARK_RIGHT_TOP 0xff000b13u
#define MARK_LEFT_BOTTOM 0xff000b10u
#define MARK_RIGHT_BOTTOM 0xff000b11u

/* The sides of a frame inside the limits. */
enum { SIDE_LEFT = 1, SIDE_RIGHT = 2, SIDE_TOP = 4, SIDE_BOTTOM = 8, SIDES_ALL = 15 };

/* What the hook saw last; read by lab logs and emulator checks. sides: the SIDE_* inside. */
struct bright_frame_wide_stats {
    unsigned int asked, lines, whole, refused, seconds;
    int frame[6];
    int limits[4];                                         /* left, top, right, bottom */
    unsigned int width, marks, sides;
};
volatile struct bright_frame_wide_stats bright_frame_wide_stats;

/* An integral positive single (the plane sizes) as an integer, 0 for anything else. */
static int single_to_int(unsigned int bits)
{
    unsigned int exponent = bits >> 23 & 0xffu;
    if (bits >> 31 || exponent < 127u || exponent > 150u) return 0;
    return (int)(((bits & 0x7fffffu) | 0x800000u) >> (150u - exponent));
}

struct frame_style {
    unsigned char rgb[3], opacity, width;
    int left, top, right, bottom;                          /* stock's clamp limits for this width */
    int line;                                              /* the width in layer pixels */
};

/* Colour and width as stock sets them before a frame, and the limits it clamps that frame to. */
static int frame_style_get(struct frame_style *s, unsigned int kind, unsigned int color, unsigned int width)
{
    int layer_w = osd_layer_width(), layer_h = osd_layer_height();
    int plane_w = single_to_int(osd_plane_width()), plane_h = single_to_int(osd_plane_height()), half;
    const unsigned char *c = bright_frame_colors + 3u * color;
    if (layer_w <= 0 || layer_h <= 0 || plane_w <= 0 || plane_h <= 0) return 0;
    s->rgb[0] = c[0];
    s->rgb[1] = c[1];
    s->rgb[2] = c[2];
    s->opacity = OPAQUE;
    bright_frame_color(kind, s->rgb, &s->opacity);
    s->width = (unsigned char)width;
    bright_frame_line_width(kind, &s->width);
    half = s->width >> 1;
    s->left = half * layer_w / plane_w;
    s->top = half * layer_h / plane_h;
    s->right = (LIMIT_X - half) * layer_w / plane_w;
    s->bottom = (LIMIT_Y - half) * layer_h / plane_h;
    s->line = (s->width * layer_w / plane_w) & 0xff;
    return s->line > 0 && s->left < s->right && s->top < s->bottom;
}

/* The sides inside the limits and the frame's part inside them; 0 when no side is inside or the frame misses the
 * layer. */
struct frame_view {
    unsigned int in;                                       /* SIDE_* */
    int x0, y0, x1, y1;
};

static int frame_view_get(const volatile int *f, const struct frame_style *s, struct frame_view *v)
{
    v->in = (f[LEFT] >= s->left && f[LEFT] <= s->right ? SIDE_LEFT : 0u) |
            (f[RIGHT] >= s->left && f[RIGHT] <= s->right ? SIDE_RIGHT : 0u) |
            (f[TOP] >= s->top && f[TOP] <= s->bottom ? SIDE_TOP : 0u) |
            (f[BOTTOM] >= s->top && f[BOTTOM] <= s->bottom ? SIDE_BOTTOM : 0u);
    v->x0 = f[LEFT] > s->left ? f[LEFT] : s->left;
    v->x1 = f[RIGHT] < s->right ? f[RIGHT] : s->right;
    v->y0 = f[TOP] > s->top ? f[TOP] : s->top;
    v->y1 = f[BOTTOM] < s->bottom ? f[BOTTOM] : s->bottom;
    return v->in != 0u && v->x0 < v->x1 && v->y0 < v->y1;
}

/* A band `line` pixels thick along the horizontal or vertical centre line (x0, y0)-(x1, y1), ending half the width
 * past both end points as a rectangle's corner does: a rectangle object inside it whose outline, half the width
 * (rounded up), fills it. */
static void frame_band(int x0, int y0, int x1, int y1, const struct frame_style *s, unsigned int tag)
{
    int outline = (s->line + 1) >> 1, in = outline >> 1, out = outline - in, half = s->line >> 1;
    int bx0 = x0 - half, by0 = y0 - half, bx1 = x1 - half + s->line, by1 = y1 - half + s->line;
    int rx0 = bx0 + in, ry0 = by0 + in, rx1 = bx1 - out, ry1 = by1 - out;
    if (rx1 <= rx0) rx1 = rx0 + 1;
    if (ry1 <= ry0) ry1 = ry0 + 1;
    osd_frame_rect(RECT_OBJECT, rx0, ry0, rx1, ry1, (unsigned int)outline, s->rgb, s->opacity, tag);
}

struct frame_mark {
    int x, y, w, h;
    unsigned int id;
};

/* A mark placed by its box's edges on the corner its art points to: x the box's left edge (right_edge 0) or right
 * edge, y its top (bottom_edge 0) or bottom edge. */
static void frame_mark_add(struct frame_mark *m, unsigned int *n, unsigned int id, int x, int right_edge, int y,
                           int bottom_edge)
{
    struct frame_mark *k = &m[*n];
    k->id = id;
    k->w = (int)icon_width(id);
    k->h = (int)icon_height(id);
    k->x = right_edge ? x - k->w : x;
    k->y = bottom_edge ? y - k->h : y;
    ++*n;
}

/* Stock's corner marks at the line ends that reach the layer's edge (see the top). Returns the number drawn. */
static unsigned int frame_marks(const volatile int *f, const struct frame_style *s, const struct frame_view *v)
{
    struct frame_mark m[8];
    unsigned int n = 0, k, j, in = v->in;
    int reach = s->line - MARK_INSET;                      /* line centre to the box: the art a line width away */
    int half = s->line >> 1;
    int x0 = v->x0 - half, x1 = v->x1 - half + s->line, y0 = v->y0 - half, y1 = v->y1 - half + s->line;
    if (in & SIDE_TOP) {
        if (!(in & SIDE_LEFT)) frame_mark_add(m, &n, MARK_LEFT_TOP, x0, 0, f[TOP] + reach, 0);
        if (!(in & SIDE_RIGHT)) frame_mark_add(m, &n, MARK_RIGHT_TOP, x1, 1, f[TOP] + reach, 0);
    }
    if (in & SIDE_BOTTOM) {
        if (!(in & SIDE_LEFT)) frame_mark_add(m, &n, MARK_LEFT_BOTTOM, x0, 0, f[BOTTOM] - reach, 1);
        if (!(in & SIDE_RIGHT)) frame_mark_add(m, &n, MARK_RIGHT_BOTTOM, x1, 1, f[BOTTOM] - reach, 1);
    }
    if (in & SIDE_LEFT) {
        if (!(in & SIDE_TOP)) frame_mark_add(m, &n, MARK_LEFT_TOP, f[LEFT] + reach, 0, y0, 0);
        if (!(in & SIDE_BOTTOM)) frame_mark_add(m, &n, MARK_LEFT_BOTTOM, f[LEFT] + reach, 0, y1, 1);
    }
    if (in & SIDE_RIGHT) {
        if (!(in & SIDE_TOP)) frame_mark_add(m, &n, MARK_RIGHT_TOP, f[RIGHT] - reach, 1, y0, 0);
        if (!(in & SIDE_BOTTOM)) frame_mark_add(m, &n, MARK_RIGHT_BOTTOM, f[RIGHT] - reach, 1, y1, 1);
    }
    for (k = 0; k < n; ++k) {
        if (m[k].w <= 0 || m[k].h <= 0 || m[k].x < x0 || m[k].y < y0 || m[k].x + m[k].w > x1 || m[k].y + m[k].h > y1)
            return 0;
        for (j = 0; j < k; ++j)
            if (m[k].x < m[j].x + m[j].w && m[j].x < m[k].x + m[k].w && m[k].y < m[j].y + m[j].h &&
                m[j].y < m[k].y + m[k].h)
                return 0;
    }
    if (!n) return 0;
    osd_plane_select(FINDER_PLANE);
    osd_object_tag_set(TAG_FRAME);
    osd_draw_style_set(MARK_STYLE);
    for (k = 0; k < n; ++k)
        osd_icon_draw(m[k].x, m[k].y, m[k].id);
    osd_plane_release();
    return n;
}

/* One frame (see the top): the whole rectangle when every side is inside, else each side inside as a line across
 * the frame's part on the layer. */
static void frame_draw(const volatile int *f, const struct frame_style *s, const struct frame_view *v,
                       unsigned int tag)
{
    osd_plane_select(FINDER_PLANE);
    if (v->in == SIDES_ALL) {
        osd_frame_rect(RECT_OBJECT, f[LEFT], f[TOP], f[RIGHT], f[BOTTOM], (unsigned int)s->line, s->rgb, s->opacity,
                       tag);
    } else {
        if (v->in & SIDE_TOP) frame_band(v->x0, f[TOP], v->x1, f[TOP], s, tag);
        if (v->in & SIDE_BOTTOM) frame_band(v->x0, f[BOTTOM], v->x1, f[BOTTOM], s, tag);
        if (v->in & SIDE_LEFT) frame_band(f[LEFT], v->y0, f[LEFT], v->y1, s, tag);
        if (v->in & SIDE_RIGHT) frame_band(f[RIGHT], v->y0, f[RIGHT], v->y1, s, tag);
    }
    osd_plane_release();
}

/* From the thunks: fp the draw function's frame, style r6, pair 1 at the two-frame site. 1 = drawn. */
__attribute__((used)) int bright_frame_wide_draw(const unsigned char *fp, unsigned int style, unsigned int pair)
{
    volatile struct bright_frame_wide_stats *st = &bright_frame_wide_stats;
    const volatile int *frame = (const volatile int *)(fp - FRAME_OFFSET);
    const volatile int *second = (const volatile int *)(fp - SECOND_OFFSET);
    struct frame_style main_style, second_style;
    struct frame_view view, second_view;
    unsigned int k;
    ++st->asked;
    for (k = 0; k < 6u; ++k)
        st->frame[k] = frame[k];
    if (!frame_style_get(&main_style, KIND_FRAME, style == 1u ? COLOR_FRAME_STYLE_1 : COLOR_FRAME, FRAME_WIDTH)) {
        ++st->refused;
        return 0;
    }
    st->limits[0] = main_style.left;
    st->limits[1] = main_style.top;
    st->limits[2] = main_style.right;
    st->limits[3] = main_style.bottom;
    st->width = (unsigned int)main_style.line;
    if (!frame_view_get(frame, &main_style, &view)) {
        st->sides = 0;
        ++st->refused;
        return 0;
    }
    if (pair && frame_style_get(&second_style, KIND_SECOND, COLOR_SECOND, SECOND_WIDTH) &&
        frame_view_get(second, &second_style, &second_view)) {
        frame_draw(second, &second_style, &second_view, TAG_SECOND);
        ++st->seconds;
    }
    frame_draw(frame, &main_style, &view, TAG_FRAME);
    st->sides = view.in;
    if (view.in == SIDES_ALL) {
        ++st->whole;
    } else {
        ++st->lines;
        st->marks += frame_marks(frame, &main_style, &view);
    }
    return 1;
}

/* At a `cmp r4, #2; beq bright_frame_corner_marks` site: r4 the frame layer's answer, r6 the style byte, fp the
 * draw function's frame. Six words keep sp as the site has it; C runs on an 8-byte aligned sp (FM_ARM32_ALIGN_SP_). */
#define BRIGHT_FRAME_WIDE_THUNK(site, pair)                                                                          \
    FM_ARM32_THUNK __attribute__((used)) static void site##_thunk(void)                                              \
    {                                                                                                               \
        __asm__ volatile("cmp r4, #2\n"                                                                             \
                         "bne 1f\n"                                                                                 \
                         "push {r0, r1, r2, r3, r4, lr}\n"                                                          \
                         "mov r0, fp\n"                                                                             \
                         "mov r1, r6\n"                                                                             \
                         "mov r2, #" #pair "\n" FM_ARM32_ALIGN_SP_ "bl bright_frame_wide_draw\n" FM_ARM32_RESTORE_SP_         \
                         "cmp r0, #0\n"                                                                             \
                         "pop {r0, r1, r2, r3, r4, lr}\n"                                                           \
                         "bne 2f\n" FM_RESUME_AT(bright_frame_corner_marks, 0) "2:\n"                               \
                         FM_RESUME_AT(bright_frame_draw_end, 0) "1:\n" FM_RESUME_AT(site, 8));                     \
    }                                                                                                               \
    FM_HOOK_LONG_BRANCH(site, site##_thunk)

BRIGHT_FRAME_WIDE_THUNK(bright_frame_wide_site, 0);
BRIGHT_FRAME_WIDE_THUNK(bright_frame_wide_pair_site, 1);
