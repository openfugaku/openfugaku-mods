/* FRAMING GUIDELINE choices as boxes and strokes (framing_guides_drawing.h). */
#include "framing_guides_drawing.h"

#define S FRAMING_GUIDES_SUBPIXEL
/* Guide lines are two display pixels wide, as the X70 overlay draws them. */
#define LINE 2
/* The quarter circle in 7.5 degree steps, cos(k * 7.5) in Q15. */
static const unsigned short quarter[13] = {
    32768, 32488, 31651, 30274, 28378, 25997, 23170, 19948, 16384, 12540, 8481, 4277, 0,
};

static int nearest(long long numerator, long long denominator)
{
    return (int)((numerator + denominator / 2) / denominator);
}

static void box(const struct framing_guides_sink *d, int x, int y, int width, int height)
{
    if (width <= 0 || height <= 0) return;
    const struct framing_guides_box shape = {(short)x, (short)y, (short)width, (short)height};
    d->box(d->context, &shape);
}

static void stroke(const struct framing_guides_sink *d, int x0, int y0, int x1, int y1, int width)
{
    const struct framing_guides_stroke shape = {
        (short)x0, (short)y0, (short)x1, (short)y1, (short)width};
    d->stroke(d->context, &shape);
}

/* Point k (0..12) of a quarter turn that starts `turns` quarter turns from
 * +X, counterclockwise, scaled by r: (cos, sin) rotated by whole turns. */
static void turn(int turns, int k, int r, int *x, int *y)
{
    const int c = (int)((long long)r * quarter[k] >> 15);
    const int s = (int)((long long)r * quarter[12 - k] >> 15);
    switch (turns & 3) {
    case 0: *x = c; *y = s; break;
    case 1: *x = -s; *y = c; break;
    case 2: *x = -c; *y = -s; break;
    default: *x = s; *y = -c; break;
    }
}

static void grid(const struct framing_guides_sink *d, int l, int t, int w, int h, int columns, int rows)
{
    for (int i = 1; i < columns; ++i)
        box(d, l + nearest((long long)w * i, columns) - 1, t, LINE, h);
    for (int i = 1; i < rows; ++i)
        box(d, l, t + nearest((long long)h * i, rows) - 1, w, LINE);
}

/* The largest centered 16:9 frame: a pair of horizontals, or on a picture
 * wider than 16:9 a pair of verticals. */
static void hd_framing(const struct framing_guides_sink *d, int l, int t, int w, int h)
{
    if (w * 9 <= h * 16) {
        const int span = (w * 9 + 8) / 16;
        box(d, l, t + (h - span) / 2, w, LINE);
        box(d, l, t + (h + span) / 2 - LINE, w, LINE);
    } else {
        const int span = (h * 16 + 4) / 9;
        box(d, l + (w - span) / 2, t, LINE, h);
        box(d, l + (w + span) / 2 - LINE, t, LINE, h);
    }
}

static void golden_ratio(const struct framing_guides_sink *d, int l, int t, int w, int h)
{
    const int x = nearest((long long)w * 381966, 1000000);
    const int y = nearest((long long)h * 381966, 1000000);
    box(d, l, t + y, w, LINE);
    box(d, l, t + h - y - LINE, w, LINE);
    box(d, l + x, t, LINE, h);
    box(d, l + w - x - LINE, t, LINE, h);
}

/* The golden rectangle's outline, its squares' dividers and the quarter arc
 * in each square, as the X70 spiral artwork draws them. The construction is
 * y-up from the bottom-left corner, unwinding from the bottom-right; the
 * other corners mirror it. */
static void golden_spiral(const struct framing_guides_sink *d, int l, int t, int w, int h, int corner)
{
    int sw = w, sh = h;
    if ((long long)w * 1000000 >= (long long)h * 1618034)
        sw = nearest((long long)h * 1618034, 1000000);
    else
        sh = (int)(((long long)w * 1000000 + 809017) / 1618034);
    const int sx = l + (w - sw) / 2, sy = t + (h - sh) / 2;
    const int width = sw * S, height = sh * S;
    box(d, sx, sy, sw, LINE);
    box(d, sx, sy + sh - LINE, sw, LINE);
    box(d, sx, sy + LINE, LINE, sh - 2 * LINE);
    box(d, sx + sw - LINE, sy + LINE, LINE, sh - 2 * LINE);
#define SCREEN_X(u) (sx * S + ((corner & 1) ? width - (u) : (u)))
#define SCREEN_Y(v) (sy * S + ((corner & 2) ? (v) : height - (v)))
    int ex = width, ey = 0, r = height;
    for (int i = 0; i < 11 && r >= 2 * S; ++i, r = (int)((long long)r * 1000000 / 1618034)) {
        int cx, cy, x, y;
        turn(i, 0, r, &x, &y);
        cx = ex - x;
        cy = ey - y;
        /* The divider closing this arc's square. */
        int x0 = cx, y0 = cy, x1 = cx, y1 = cy;
        if ((i & 3) == 0) y1 += r;
        else if ((i & 3) == 1) x0 -= r;
        else if ((i & 3) == 2) y0 -= r;
        else x1 += r;
        stroke(d, SCREEN_X(x0), SCREEN_Y(y0), SCREEN_X(x1), SCREEN_Y(y1), LINE * S);
        /* A coarser step on a smaller arc keeps every chord within a pixel. */
        const int step = r >= 160 * S ? 1 : r >= 40 * S ? 2 : r >= 12 * S ? 4 : 6;
        for (int k = step; k <= 12; k += step) {
            turn(i, k, r, &x, &y);
            stroke(d, SCREEN_X(ex), SCREEN_Y(ey), SCREEN_X(cx + x), SCREEN_Y(cy + y), LINE * S);
            ex = cx + x;
            ey = cy + y;
        }
    }
#undef SCREEN_X
#undef SCREEN_Y
}

/* Both diagonals, the reciprocal from each corner to the far long side, a
 * vertical and a horizontal through each eye (a reciprocal's foot on the
 * other diagonal) and a dot of radius five on each eye. */
static void dynamic_symmetry(const struct framing_guides_sink *d, int l, int t, int w, int h)
{
    const long long ww = (long long)w * w * S * S, hh = (long long)h * h * S * S;
    const int x = l * S, y = t * S, right = (l + w) * S, bottom = (t + h) * S;
    const int run_x = w >= h ? (int)(hh / (w * S)) : w * S;
    const int run_y = w >= h ? h * S : (int)(ww / (h * S));
    const int eye_x = (int)((long long)w * S * hh / (ww + hh));
    const int eye_y = (int)((long long)h * S * ww / (ww + hh));
    const int width = LINE * S;
    stroke(d, x, y, right, bottom, width);
    stroke(d, right, y, x, bottom, width);
    stroke(d, x, y, x + run_x, y + run_y, width);
    stroke(d, right, y, right - run_x, y + run_y, width);
    stroke(d, x, bottom, x + run_x, bottom - run_y, width);
    stroke(d, right, bottom, right - run_x, bottom - run_y, width);
    stroke(d, x + eye_x, y, x + eye_x, bottom, width);
    stroke(d, right - eye_x, y, right - eye_x, bottom, width);
    stroke(d, x, y + eye_y, right, y + eye_y, width);
    stroke(d, x, bottom - eye_y, right, bottom - eye_y, width);
    /* A dot is a ring of radius 2.5 drawn five pixels wide. */
    for (int i = 0; i < 4; ++i) {
        const int cx = i & 1 ? right - eye_x : x + eye_x;
        const int cy = i & 2 ? bottom - eye_y : y + eye_y;
        int px = cx + 5 * S / 2, py = cy;
        for (int k = 1; k <= 8; ++k) {
            int dx, dy;
            turn(k >> 1, (k & 1) * 6, 5 * S / 2, &dx, &dy); /* k * 45 degrees */
            stroke(d, px, py, cx + dx, cy + dy, 5 * S);
            px = cx + dx;
            py = cy + dy;
        }
    }
}

int framing_guides_draw(const struct framing_guides_sink *d, int guide, int l, int t, int w, int h)
{
    if (w < 8 || h < 8) return 0;
    switch (guide) {
    case FRAMING_GUIDES_GRID_9: grid(d, l, t, w, h, 3, 3); return 1;
    case FRAMING_GUIDES_GRID_24: grid(d, l, t, w, h, 6, 4); return 1;
    case FRAMING_GUIDES_HD_FRAMING: hd_framing(d, l, t, w, h); return 1;
    case FRAMING_GUIDES_GOLDEN_RATIO: golden_ratio(d, l, t, w, h); return 1;
    case FRAMING_GUIDES_DYNAMIC_SYMMETRY: dynamic_symmetry(d, l, t, w, h); return 1;
    default:
        if (guide < FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT || guide > FRAMING_GUIDES_SPIRAL_TOP_RIGHT) return 0;
        golden_spiral(d, l, t, w, h, guide - FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT);
        return 1;
    }
}
