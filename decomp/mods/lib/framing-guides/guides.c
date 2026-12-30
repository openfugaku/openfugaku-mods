/* FRAMING GUIDELINE geometry as row spans (framing_guides.h). */
#include "framing_guides.h"

static unsigned int isqrt(unsigned long long v)
{
    unsigned long long r = 0, bit = 1ull << 62;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (unsigned int)r;
}

void framing_guides_area(unsigned int width, unsigned int height, int *left, int *top, int *area_width,
                         int *area_height)
{
    int w = (int)width, h = (int)height;
    if (w * 2 > h * 3)
        w = h * 3 / 2;
    else
        h = w * 2 / 3;
    *left = ((int)width - w) / 2;
    *top = ((int)height - h) / 2;
    *area_width = w;
    *area_height = h;
}

/* The golden spiral in a w x h golden rectangle at (x, y): squares cut from the left, top, right
 * and bottom in turn, one quarter arc in each, winding into the bottom right; flip_x and flip_y
 * mirror it into the other corners. */
static void spiral(struct framing_guides_plan *g, int x, int y, int w, int h, int flip_x, int flip_y)
{
    int rx = 0, ry = 0, rw = w, rh = h;
    for (unsigned int d = 0; g->arcs < FRAMING_GUIDES_ARCS && rw > 1 && rh > 1; d = (d + 1) & 3) {
        struct framing_guides_arc a;
        if (d == 0) {
            a = (struct framing_guides_arc){rx + rh, ry + rh, rh, -1, -1};
            rx += rh, rw -= rh;
        } else if (d == 1) {
            a = (struct framing_guides_arc){rx, ry + rw, rw, 1, -1};
            ry += rw, rh -= rw;
        } else if (d == 2) {
            a = (struct framing_guides_arc){rx + rw - rh, ry, rh, 1, 1};
            rw -= rh;
        } else {
            a = (struct framing_guides_arc){rx + rw, ry + rh - rw, rw, -1, 1};
            rh -= rw;
        }
        if (a.r < 1 || rw < 0 || rh < 0)
            break;
        if (flip_x)
            a.cx = w - a.cx, a.sx = -a.sx;
        if (flip_y)
            a.cy = h - a.cy, a.sy = -a.sy;
        a.cx += x, a.cy += y;
        g->arc[g->arcs++] = a;
    }
}

int framing_guides_plan(struct framing_guides_plan *g, int guide, int l, int t, int w, int h, int thickness)
{
    g->verticals = g->horizontals = g->segments = g->arcs = g->dots = 0;
    g->dot_radius = 0;
    g->left = l, g->top = t, g->right = l + w, g->bottom = t + h;
    g->thickness = thickness > 0 ? thickness : 1;
    if (w < 3 || h < 3)
        return 0;
    if (guide == FRAMING_GUIDES_GOLDEN_RATIO) {      /* 1/phi^2 = 0.381966, 1/phi = 0.618034 */
        g->verticals = g->horizontals = 2;
        g->vertical[0] = l + (int)((long long)w * 381966 / 1000000);
        g->vertical[1] = l + (int)((long long)w * 618034 / 1000000);
        g->horizontal[0] = t + (int)((long long)h * 381966 / 1000000);
        g->horizontal[1] = t + (int)((long long)h * 618034 / 1000000);
        return 1;
    }
    if (guide >= FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT && guide <= FRAMING_GUIDES_SPIRAL_TOP_RIGHT) {
        unsigned int corner = (unsigned int)(guide - FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT);
        int right = corner & 1, bottom = !(corner >> 1);
        int sw = w, sh = h;                          /* the golden rectangle fitted in the picture */
        if ((long long)w * 1000000 >= (long long)h * 1618034)
            sw = (int)(((long long)h * 1618034 + 500000) / 1000000);
        else
            sh = (int)(((long long)w * 1000000 + 809017) / 1618034);
        spiral(g, l + (w - sw) / 2, t + (h - sh) / 2, sw, sh, !right, !bottom);
        return 1;
    }
    if (guide == FRAMING_GUIDES_DYNAMIC_SYMMETRY) {
        /* Both diagonals; from each corner the reciprocal to the far long side; the eyes are the
         * reciprocals' feet, with a line through each and a dot on each. */
        long long ww = (long long)w * w, hh = (long long)h * h;
        int ex = (int)((long long)w * hh / (ww + hh)), ey = (int)((long long)h * ww / (ww + hh));
        int run = (int)(hh / w);
        const struct framing_guides_segment s[FRAMING_GUIDES_SEGMENTS] = {
            {l, t, l + w, t + h}, {l + w, t, l, t + h},
            {l, t, l + run, t + h}, {l + w, t, l + w - run, t + h},
            {l + run, t, l, t + h}, {l + w - run, t, l + w, t + h},
        };
        for (unsigned int i = 0; i < FRAMING_GUIDES_SEGMENTS; ++i)
            g->segment[g->segments++] = s[i];
        g->verticals = g->horizontals = 2;
        g->vertical[0] = l + ex, g->vertical[1] = l + w - ex;
        g->horizontal[0] = t + ey, g->horizontal[1] = t + h - ey;
        g->dots = FRAMING_GUIDES_EYES;
        g->dot_radius = g->thickness * 3;
        for (unsigned int i = 0; i < FRAMING_GUIDES_EYES; ++i) {
            g->dot_x[i] = i & 1 ? l + w - ex : l + ex;
            g->dot_y[i] = i & 2 ? t + h - ey : t + ey;
        }
        return 1;
    }
    return 0;
}

static void add(const struct framing_guides_plan *g, struct osd_rle_span *spans, unsigned int *n, int x0, int x1,
                unsigned int color)
{
    if (x0 < g->left)
        x0 = g->left;
    if (x1 > g->right)
        x1 = g->right;
    if (x0 >= x1 || *n == FRAMING_GUIDES_ROW_SPANS)
        return;
    spans[(*n)++] = (struct osd_rle_span){(unsigned int)x0, (unsigned int)x1, color};
}

static int segment_x(const struct framing_guides_segment *s, int y)
{
    return s->x0 + (int)((long long)(y - s->y0) * (s->x1 - s->x0) / (s->y1 - s->y0));
}

static int arc_x(const struct framing_guides_arc *a, int dy)
{
    if (dy < -a->r)
        dy = -a->r;
    if (dy > a->r)
        dy = a->r;
    return a->cx + a->sx * (int)isqrt((unsigned long long)((long long)a->r * a->r - (long long)dy * dy));
}

unsigned int framing_guides_row(const struct framing_guides_plan *g, int y, unsigned int color,
                                struct osd_rle_span *spans)
{
    int half = g->thickness / 2, t = g->thickness;
    unsigned int n = 0;
    if (y < g->top || y >= g->bottom)
        return 0;
    for (unsigned int i = 0; i < g->horizontals; ++i)
        if (y >= g->horizontal[i] - half && y < g->horizontal[i] - half + t)
            add(g, spans, &n, g->left, g->right, color);
    for (unsigned int i = 0; i < g->verticals; ++i)
        add(g, spans, &n, g->vertical[i] - half, g->vertical[i] - half + t, color);
    for (unsigned int i = 0; i < g->segments; ++i) {
        const struct framing_guides_segment *s = &g->segment[i];
        if (y < s->y0 || y >= s->y1)
            continue;
        int a = segment_x(s, y), b = segment_x(s, y + 1 < s->y1 ? y + 1 : s->y1);
        add(g, spans, &n, (a < b ? a : b) - half, (a > b ? a : b) - half + t, color);
    }
    for (unsigned int i = 0; i < g->arcs; ++i) {
        const struct framing_guides_arc *a = &g->arc[i];
        int dy = y - a->cy;
        if (a->sy > 0 ? dy < 0 || dy > a->r : dy > 0 || dy < -a->r)
            continue;
        int next = dy + 1;                           /* the next row, kept inside the quarter */
        if (a->sy < 0 && next > 0)
            next = 0;
        int x0 = arc_x(a, dy), x1 = arc_x(a, next);
        add(g, spans, &n, (x0 < x1 ? x0 : x1) - half, (x0 > x1 ? x0 : x1) - half + t, color);
    }
    for (unsigned int i = 0; i < g->dots; ++i) {
        int dy = y - g->dot_y[i], r = g->dot_radius;
        if (dy < -r || dy > r)
            continue;
        int dx = (int)isqrt((unsigned long long)(r * r - dy * dy));
        add(g, spans, &n, g->dot_x[i] - dx, g->dot_x[i] + dx + 1, color);
    }
    /* Sort by x0, then merge overlapping or touching spans. */
    for (unsigned int i = 1; i < n; ++i)
        for (unsigned int j = i; j && spans[j - 1].x0 > spans[j].x0; --j) {
            struct osd_rle_span swap = spans[j];
            spans[j] = spans[j - 1];
            spans[j - 1] = swap;
        }
    unsigned int merged = 0;
    for (unsigned int i = 0; i < n; ++i) {
        if (merged && spans[i].x0 <= spans[merged - 1].x1) {
            if (spans[i].x1 > spans[merged - 1].x1)
                spans[merged - 1].x1 = spans[i].x1;
        } else {
            spans[merged++] = spans[i];
        }
    }
    return merged;
}
