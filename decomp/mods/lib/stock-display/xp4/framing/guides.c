/* X-Processor 4 (X-T3 5.11): the added guide over the framed
 * picture in the REC live view, as a lib/menu/screen-overlays painter on the rear screen's
 * 720x480 frame and the viewfinder's frame (1280x960, 1024x768 on the X-S10).
 *
 * The picture is framing.c's (FM_Xp4Framing_picture): the ratio's centered crop of the 3:2 live view,
 * the whole live view at 3:2, nothing outside REC, with a menu open or at a native 16:9 or 1:1.
 * The guides are drawn under the stock pixels already in the frame, as the stock grid is, so the
 * shooting information stays in front. Both displays show square pixels, so the geometry is
 * solved in frame pixels, with integer arithmetic:
 *   GOLDEN RATIO     four lines at 0.382 and 0.618 of the picture's width and height;
 *   GOLDEN SPIRAL    the golden rectangle fitted in the picture, its square construction and the
 *                    quarter-circle spiral, turned to the selected corner as the X70's
 *                    (lib/framing/icons.py: BOTTOM RIGHT mirrors BOTTOM LEFT across the vertical
 *                    axis, TOP LEFT across the horizontal one, TOP RIGHT across both);
 *   DYNAMIC SYMMETRY both diagonals, the four reciprocals, the lines through the four eyes and a
 *                    dot on each eye, over the whole picture (camera/canvas-guides). */
#include "x70_osd_frame.h"
#include "framing_picture.h"

enum {
    GUIDE_COLOR = 0xc0ffffffu,  /* 75 % white */
};

/* Stroke width for the current frame: 2 on the rear screen, 3 in the viewfinder. */
static int stroke;

static void rect(int x, int y, int width, int height)
{
    x70_osd_fill_rect_under(x, y, width, height, GUIDE_COLOR);
}

static void plot(int x, int y)
{
    rect(x - stroke / 2, y - stroke / 2, stroke, stroke);
}

static void line(int x0, int y0, int x1, int y1)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, error = dx + dy, twice;
    for (;;) {
        plot(x0, y0);
        if (x0 == x1 && y0 == y1) return;
        twice = 2 * error;
        if (twice >= dy) { error += dy; x0 += sx; }
        if (twice <= dx) { error += dx; y0 += sy; }
    }
}

static unsigned int isqrt(unsigned int value)
{
    unsigned int root = 0, bit = 1u << 30;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= root + bit) { value -= root + bit; root = (root >> 1) + bit; }
        else root >>= 1;
        bit >>= 2;
    }
    return root;
}

/* The quarter circle of radius r about (cx, cy) in the quadrant (sx, sy), signs of +-1. */
static void arc(int cx, int cy, int r, int sx, int sy)
{
    int d, e, last = r * 724 / 1024 + 1;
    for (d = 0; d <= last && d <= r; ++d) {
        e = (int)isqrt((unsigned int)(r * r - d * d));
        plot(cx + sx * d, cy + sy * e);
        plot(cx + sx * e, cy + sy * d);
    }
}

static void golden_ratio(const struct FM_crop_rect *p)
{
    int l = (int)p->left, t = (int)p->top, w = (int)p->width, h = (int)p->height;
    int x = (w * 382 + 500) / 1000, y = (h * 382 + 500) / 1000;
    rect(l, t + y, w, stroke);
    rect(l, t + h - y - stroke, w, stroke);
    rect(l + x, t, stroke, h);
    rect(l + w - x - stroke, t, stroke, h);
}

/* The construction runs in the golden rectangle's own coordinates with y up from its bottom edge,
 * as icons.py builds it; screen() maps them, mirrored for the selected corner. */
static int golden_left, golden_top, golden_width, golden_height, mirror_x, mirror_y;

static int screen_x(int u) { return golden_left + (mirror_x ? golden_width - u : u); }
static int screen_y(int v) { return golden_top + (mirror_y ? v : golden_height - v); }

static void spiral_arc(int u, int v, int r, int su, int sv)
{
    arc(screen_x(u), screen_y(v), r, mirror_x ? -su : su, mirror_y ? sv : -sv);
}

static void spiral_line(int u0, int v0, int u1, int v1)
{
    line(screen_x(u0), screen_y(v0), screen_x(u1), screen_y(v1));
}

static void golden_spiral(const struct FM_crop_rect *p, unsigned int corner)
{
    int x = 0, y = 0, w, h, side, step;
    unsigned int width = p->width, height = p->height;
    if (width * 1000 >= height * 1618) {
        golden_height = (int)height;
        golden_width = (int)((height * 1618 + 500) / 1000);
    } else {
        golden_width = (int)width;
        golden_height = (int)((width * 1000 + 809) / 1618);
    }
    golden_left = (int)p->left + ((int)width - golden_width) / 2;
    golden_top = (int)p->top + ((int)height - golden_height) / 2;
    mirror_x = corner & 1;   /* BOTTOM RIGHT, TOP RIGHT */
    mirror_y = corner >> 1;  /* TOP LEFT, TOP RIGHT */
    w = golden_width;
    h = golden_height;
    rect(golden_left, golden_top, w, stroke);
    rect(golden_left, golden_top + h - stroke, w, stroke);
    rect(golden_left, golden_top, stroke, h);
    rect(golden_left + w - stroke, golden_top, stroke, h);
    for (step = 0; step < 11; ++step) {
        side = w < h ? w : h;
        switch (step & 3) {
        case 0:   /* the square at the right */
            spiral_line(x + w - side, y, x + w - side, y + h);
            spiral_arc(x + w - side, y, side, 1, 1);
            w -= side;
            break;
        case 1:   /* at the top */
            spiral_line(x, y + h - side, x + w, y + h - side);
            spiral_arc(x + w, y + h - side, side, -1, 1);
            h -= side;
            break;
        case 2:   /* at the left */
            spiral_line(x + side, y, x + side, y + h);
            spiral_arc(x + side, y + h, side, -1, -1);
            x += side;
            w -= side;
            break;
        default:  /* at the bottom */
            spiral_line(x, y + side, x + w, y + side);
            spiral_arc(x, y + side, side, 1, -1);
            y += side;
            h -= side;
            break;
        }
        if ((w < h ? w : h) < 3) return;
    }
}

static void dot(int cx, int cy, int r)
{
    int dy, dx;
    for (dy = -r; dy <= r; ++dy) {
        dx = (int)isqrt((unsigned int)(r * r - dy * dy));
        rect(cx - dx, cy + dy, 2 * dx + 1, 1);
    }
}

static void dynamic_symmetry(const struct FM_crop_rect *p)
{
    unsigned int w = p->width, h = p->height, diagonal = w * w + h * h;
    int l = (int)p->left, t = (int)p->top, r = (int)p->left + (int)w, b = (int)p->top + (int)h;
    /* A reciprocal from a corner meets the long side opposite that corner. */
    int near_x = (int)(w >= h ? h * h / w : w), near_y = (int)(w >= h ? h : w * w / h);
    /* Each eye is a corner's foot on the other diagonal. */
    int eye_x = (int)(w * h * h / diagonal), eye_y = (int)(h * h * h / diagonal), i;
    line(l, t, r, b);
    line(r, t, l, b);
    line(l, t, l + near_x, t + near_y);
    line(r, t, r - near_x, t + near_y);
    line(l, b, l + near_x, b - near_y);
    line(r, b, r - near_x, b - near_y);
    rect(l + eye_x - stroke / 2, t, stroke, (int)h);
    rect(r - eye_x - stroke / 2, t, stroke, (int)h);
    rect(l, t + eye_y - stroke / 2, (int)w, stroke);
    rect(l, b - eye_y - stroke / 2, (int)w, stroke);
    for (i = 0; i < 4; ++i)
        dot(i & 1 ? r - eye_x : l + eye_x, i & 2 ? b - eye_y : t + eye_y, 2 * stroke + 1);
}

void FM_Xp4Framing_guides(void)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    struct FM_crop_rect picture;
    if (framing.guide < FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO || !FM_Xp4Framing_picture(&framing, &picture)) return;
    stroke = x70_osd_frame_width() >= XPP_OVERLAY_EVF_WIDTH ? 3 : 2;
    if (framing.guide == FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO) golden_ratio(&picture);
    else if (framing.guide == FM_STOCK_DISPLAY_GUIDE_DYNAMIC_SYMMETRY) dynamic_symmetry(&picture);
    else golden_spiral(&picture, (unsigned int)(framing.guide - FM_STOCK_DISPLAY_GUIDE_SPIRAL_BOTTOM_LEFT));
}

/* The guides span the frame, outside the corner the X-T4's live view gives painters by default
 * (x70_screen_overlay_register_full_frame). Called from an interrupt callback: it only reads. */
int FM_Xp4Framing_guidesFullFrame(void)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    return framing.guide >= FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO && FM_Xp4Framing_pictureShown(&framing);
}
