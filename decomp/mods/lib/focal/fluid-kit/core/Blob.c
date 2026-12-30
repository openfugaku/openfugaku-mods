/* Rounded rectangles melted together: the contract is in include/Blob.h.
 * Ported from Fluid Kit's blur/blob.ts (MIT, Copyright (c) 2026 Mikhail
 * Mogilnikov); PORT.md maps the names one to one. Upstream builds dynamic
 * arrays and a path string; this keeps the caller's fixed arrays and emits
 * outline edges, which the camera and the browser both draw.
 *
 * The working set is one static scratch record: a build runs from a component
 * pass on the UI task, one at a time, and never nests. The output lives in the
 * caller's blob, so nothing here allocates. */
#include "Blob.h"

#include "FluidMath.h"
#include "focal_motion_math.h"

#define BLOB_EPS 1e-6f
#define BLOB_JOIN 0.1f
#define MAX_GEOMS 8
#define MAX_STEPS 8
#define MAX_FILLETS 16
#define MAX_CUTS 48
#define MAX_PIECES 64
#define PI 3.14159265358979323846f
#define HALF_PI 1.57079632679489661923f
#define TAU 6.28318530717958647692f

struct blob_arc { float x, y, r; };

/* A side of a grown shape, or one of its corner arcs. */
struct blob_geom {
    int kind; /* 0 horizontal side, 1 vertical side, 2 arc */
    float x0, y0, x1, y1;
    float x, y, r, sx, sy;
};

struct blob_step {
    int line;
    float x0, y0, x1, y1;
    float x, y, r, a0, len;
};

struct blob_track {
    struct blob_step steps[MAX_STEPS];
    float starts[MAX_STEPS];
    float length;
};

struct blob_fillet {
    struct blob_arc arc;
    float tax, tay, tbx, tby;
};

/* A piece of the union's outline: part of a shape's track, or part of a
 * fillet arc. Ends are where a pen enters and leaves it. */
struct blob_piece {
    int kind; /* 0 track, 1 fillet arc */
    int shape; /* the track's shape, or the fillet's index */
    float s0, s1;
    struct blob_arc arc;
    float sx, sy, ex, ey;
};

struct blob_scratch {
    struct blob_track tracks[FOCAL_FLUID_BLOB_SHAPES];
    struct blob_fillet fillets[MAX_FILLETS];
    unsigned char fillet_count;
    unsigned char fillet_shape[MAX_FILLETS];
    unsigned char fillet_other[MAX_FILLETS];
    float track_cuts[FOCAL_FLUID_BLOB_SHAPES][MAX_CUTS * 2];
    unsigned char track_cut_count[FOCAL_FLUID_BLOB_SHAPES];
    float arc_cuts[MAX_FILLETS][16];
    unsigned char arc_cut_count[MAX_FILLETS];
    struct blob_piece pieces[MAX_PIECES];
    unsigned char piece_count;
    float centers[FOCAL_FLUID_BLOB_SHAPES][2];
    struct Focal_FluidShape shapes[FOCAL_FLUID_BLOB_SHAPES];
    unsigned int shape_count;
    float rho;
};

static struct blob_scratch scratch;

static float blob_sq(float v) { return v * v; }
static float blob_clamp(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
static float blob_dist(float ax, float ay, float bx, float by)
{
    return fluid_sqrt(blob_sq(ax - bx) + blob_sq(ay - by));
}
static float blob_wrap(float a)
{
    return a - TAU * fluid_ceil((a - PI) / TAU);
}

float Focal_FluidBlobShapeRadius(const struct Focal_FluidShape *shape)
{
    float radius;
    if (!shape) return 0.0f;
    radius = shape->radius;
    if (radius > shape->width * 0.5f) radius = shape->width * 0.5f;
    if (radius > shape->height * 0.5f) radius = shape->height * 0.5f;
    return radius > 0.0f ? radius : 0.0f;
}

float Focal_FluidRoundedBox(float px, float py, struct Focal_FluidBox box)
{
    const float hx = box.width * 0.5f;
    const float hy = box.height * 0.5f;
    const float qx = fluid_abs(px - (box.x + hx)) - (hx - box.radius);
    const float qy = fluid_abs(py - (box.y + hy)) - (hy - box.radius);
    const float ox = qx > 0.0f ? qx : 0.0f;
    const float oy = qy > 0.0f ? qy : 0.0f;
    const float inside = qx > qy ? qx : qy;
    return fluid_sqrt(ox * ox + oy * oy) + (inside < 0.0f ? inside : 0.0f) -
        box.radius;
}

float Focal_FluidPolygon(float px, float py,
                         const struct Focal_FluidPoint *points,
                         unsigned int count)
{
    float d = FLUID_INFINITY;
    float sign = 1.0f;
    unsigned int i, j;
    if (!points || !count) return d;
    j = count - 1;
    for (i = 0; i < count; ++i) {
        const float xi = points[i].x, yi = points[i].y;
        const float xj = points[j].x, yj = points[j].y;
        const float ex = xj - xi, ey = yj - yi;
        const float wx = px - xi, wy = py - yi;
        const float len = ex * ex + ey * ey;
        const float t = len > 0.0f ?
            blob_clamp((wx * ex + wy * ey) / len, 0.0f, 1.0f) : 0.0f;
        const float bx = wx - ex * t, by = wy - ey * t;
        const int above = py >= yi, below = py < yj;
        const int left = ex * wy > ey * wx;
        j = i;
        if (bx * bx + by * by < d) d = bx * bx + by * by;
        if ((above && below && left) || (!above && !below && !left)) sign = -sign;
    }
    return sign * fluid_sqrt(d);
}

/* The sides and corner arcs of a shape grown by grow: upstream's pieces(). */
static unsigned int blob_geoms(const struct Focal_FluidShape *s, float grow,
                               struct blob_geom *out)
{
    const float l = s->x + s->radius;
    const float t = s->y + s->radius;
    const float rr = s->x + s->width - s->radius;
    const float b = s->y + s->height - s->radius;
    const float r = s->radius + grow;
    unsigned int count = 0;
    out[count++] = (struct blob_geom){0, l, t - r, rr, t - r, 0, 0, 0, 0, 0};
    out[count++] = (struct blob_geom){0, l, b + r, rr, b + r, 0, 0, 0, 0, 0};
    out[count++] = (struct blob_geom){1, l - r, t, l - r, b, 0, 0, 0, 0, 0};
    out[count++] = (struct blob_geom){1, rr + r, t, rr + r, b, 0, 0, 0, 0, 0};
    if (r > BLOB_EPS) {
        out[count++] = (struct blob_geom){2, 0, 0, 0, 0, l, t, r, -1, -1};
        out[count++] = (struct blob_geom){2, 0, 0, 0, 0, rr, t, r, 1, -1};
        out[count++] = (struct blob_geom){2, 0, 0, 0, 0, rr, b, r, 1, 1};
        out[count++] = (struct blob_geom){2, 0, 0, 0, 0, l, b, r, -1, 1};
    }
    return count;
}

static int blob_onArc(const struct blob_geom *a, float x, float y)
{
    return (x - a->x) * a->sx >= -BLOB_EPS &&
        (y - a->y) * a->sy >= -BLOB_EPS;
}

static void blob_push(float *out, int *count, int capacity, float x, float y)
{
    if (*count >= capacity) return;
    out[2 * *count] = x;
    out[2 * *count + 1] = y;
    ++*count;
}

/* Where the line x = c (vertical) or y = c, from lo to hi, meets an arc. */
static void blob_lineArc(int vertical, float c, float lo, float hi,
                         const struct blob_geom *a, float *out, int *count,
                         int capacity)
{
    const float d = c - (vertical ? a->x : a->y);
    float h;
    int k;
    if (fluid_abs(d) > a->r + BLOB_EPS) return;
    h = fluid_sqrt(a->r * a->r - d * d > 0.0f ? a->r * a->r - d * d : 0.0f);
    for (k = 0; k < 2; ++k) {
        const float along = (vertical ? a->y : a->x) + (k ? h : -h);
        const float px = vertical ? c : along;
        const float py = vertical ? along : c;
        if (along < lo - BLOB_EPS || along > hi + BLOB_EPS) continue;
        if (!blob_onArc(a, px, py)) continue;
        blob_push(out, count, capacity, px, py);
    }
}

static void blob_cross(const struct blob_geom *p, const struct blob_geom *q,
                       float *out, int *count, int capacity)
{
    if (p->kind == 2 && q->kind != 2) { blob_cross(q, p, out, count, capacity); return; }
    if (p->kind == 1 && q->kind == 0) { blob_cross(q, p, out, count, capacity); return; }
    if (p->kind == 0 && q->kind == 1) {
        if (q->x0 >= p->x0 - BLOB_EPS && q->x0 <= p->x1 + BLOB_EPS &&
            p->y0 >= q->y0 - BLOB_EPS && p->y0 <= q->y1 + BLOB_EPS)
            blob_push(out, count, capacity, q->x0, p->y0);
    } else if (p->kind == 0 && q->kind == 2) {
        blob_lineArc(0, p->y0, p->x0, p->x1, q, out, count, capacity);
    } else if (p->kind == 1 && q->kind == 2) {
        blob_lineArc(1, p->x0, p->y0, p->y1, q, out, count, capacity);
    } else if (p->kind == 2 && q->kind == 2) {
        const float dx = q->x - p->x, dy = q->y - p->y;
        const float d = fluid_sqrt(dx * dx + dy * dy);
        float a, h, mx, my;
        int k;
        if (d < BLOB_EPS || d > p->r + q->r + BLOB_EPS ||
            d < fluid_abs(p->r - q->r) - BLOB_EPS) return;
        a = (p->r * p->r - q->r * q->r + d * d) / (2.0f * d);
        h = fluid_sqrt(p->r * p->r - a * a > 0.0f ? p->r * p->r - a * a : 0.0f);
        mx = p->x + dx * a / d;
        my = p->y + dy * a / d;
        for (k = 0; k < 2; ++k) {
            const float s = k ? 1.0f : -1.0f;
            const float x = mx - s * dy * h / d;
            const float y = my + s * dx * h / d;
            if (!blob_onArc(p, x, y) || !blob_onArc(q, x, y)) continue;
            blob_push(out, count, capacity, x, y);
        }
    }
}

/* Where the grown outlines of two shapes cross, without duplicates. */
static int blob_crossings(const struct Focal_FluidShape *a,
                          const struct Focal_FluidShape *b, float grow,
                          float *out, int capacity)
{
    struct blob_geom pa[MAX_GEOMS], pb[MAX_GEOMS];
    const unsigned int na = blob_geoms(a, grow, pa);
    const unsigned int nb = blob_geoms(b, grow, pb);
    float found[32];
    int count = 0, kept = 0, i, j;
    unsigned int p, q;
    for (p = 0; p < na; ++p)
        for (q = 0; q < nb; ++q) blob_cross(&pa[p], &pb[q], found, &count, 16);
    for (i = 0; i < count; ++i) {
        int duplicate = 0;
        for (j = 0; j < kept; ++j)
            if (fluid_abs(out[2 * j] - found[2 * i]) < 1e-4f &&
                fluid_abs(out[2 * j + 1] - found[2 * i + 1]) < 1e-4f) duplicate = 1;
        if (duplicate || kept >= capacity) continue;
        out[2 * kept] = found[2 * i];
        out[2 * kept + 1] = found[2 * i + 1];
        ++kept;
    }
    return kept;
}

/* The nearest point on a shape's outline, measured from outside it. */
static void blob_closest(const struct Focal_FluidShape *s, float x, float y,
                         float *ox, float *oy)
{
    const float mx = blob_clamp(x, s->x + s->radius,
                                s->x + s->width - s->radius);
    const float my = blob_clamp(y, s->y + s->radius,
                                s->y + s->height - s->radius);
    const float d = blob_dist(x, y, mx, my);
    const float divisor = d > 0.0f ? d : 1.0f;
    *ox = mx + (x - mx) / divisor * s->radius;
    *oy = my + (y - my) / divisor * s->radius;
}

/* The outline of a rounded rectangle as a closed track, clockwise from the
 * top-left end of its top side: sides and quarter arcs, each with a length,
 * so a point on the outline has a position s. */
static void blob_track(const struct Focal_FluidShape *s, struct blob_track *track)
{
    const float r = s->radius;
    const float l = s->x + r;
    const float t = s->y + r;
    const float rr = s->x + s->width - r;
    const float b = s->y + s->height - r;
    const float quarter = r * HALF_PI;
    float length = 0.0f;
    unsigned int i;
    track->steps[0] = (struct blob_step){1, l, s->y, rr, s->y, 0, 0, 0, 0, rr - l};
    track->steps[1] = (struct blob_step){0, 0, 0, 0, 0, rr, t, r, -HALF_PI, quarter};
    track->steps[2] = (struct blob_step){1, rr + r, t, rr + r, b, 0, 0, 0, 0, b - t};
    track->steps[3] = (struct blob_step){0, 0, 0, 0, 0, rr, b, r, 0.0f, quarter};
    track->steps[4] = (struct blob_step){1, rr, b + r, l, b + r, 0, 0, 0, 0, rr - l};
    track->steps[5] = (struct blob_step){0, 0, 0, 0, 0, l, b, r, HALF_PI, quarter};
    track->steps[6] = (struct blob_step){1, l - r, b, l - r, t, 0, 0, 0, 0, b - t};
    track->steps[7] = (struct blob_step){0, 0, 0, 0, 0, l, t, r, PI, quarter};
    for (i = 0; i < MAX_STEPS; ++i) {
        track->starts[i] = length;
        length += track->steps[i].len;
    }
    track->length = length;
}

static void blob_pointOn(const struct blob_step *step, float u, float *x, float *y)
{
    if (step->line) {
        const float k = step->len > 0.0f ? u / step->len : 0.0f;
        *x = step->x0 + (step->x1 - step->x0) * k;
        *y = step->y0 + (step->y1 - step->y0) * k;
    } else {
        const float angle = step->a0 + (step->r > 0.0f ? u / step->r : 0.0f);
        const struct Focal_SinCos trig = Focal_sinCos(angle);
        *x = step->x + step->r * trig.cos;
        *y = step->y + step->r * trig.sin;
    }
}

static void blob_pointAt(const struct blob_track *track, float s, float *x, float *y)
{
    int k;
    if (track->length <= 0.0f) { *x = *y = 0.0f; return; }
    s = s - track->length * fluid_floor(s / track->length);
    for (k = MAX_STEPS - 1; k >= 0; --k)
        if (s >= track->starts[k]) {
            blob_pointOn(&track->steps[k], s - track->starts[k], x, y);
            return;
        }
    blob_pointOn(&track->steps[0], 0.0f, x, y);
}

/* Where a point is along the track; the nearest point when it is off it. */
static float blob_locate(const struct blob_track *track, float px, float py)
{
    float best = FLUID_INFINITY, at = 0.0f;
    unsigned int k;
    for (k = 0; k < MAX_STEPS; ++k) {
        const struct blob_step *step = &track->steps[k];
        float u, x, y, d;
        if (step->line) {
            const float ex = step->x1 - step->x0;
            const float ey = step->y1 - step->y0;
            const float len2 = ex * ex + ey * ey;
            u = len2 > 0.0f ? blob_clamp(((px - step->x0) * ex +
                (py - step->y0) * ey) / len2, 0.0f, 1.0f) * step->len : 0.0f;
        } else {
            float delta = fluid_atan2(py - step->y, px - step->x) - step->a0;
            delta -= TAU * fluid_floor((delta + PI) / TAU);
            u = blob_clamp(delta, 0.0f, HALF_PI) * step->r;
        }
        blob_pointOn(step, u, &x, &y);
        d = blob_sq(x - px) + blob_sq(y - py);
        if (d < best - 1e-12f) { best = d; at = track->starts[k] + u; }
    }
    return at;
}

/* Where a fillet's arc is along its own sweep, 0 at its first tangent point
 * and 1 at its second. */
static float blob_alongFillet(const struct blob_fillet *f, float x, float y)
{
    const float a0 = fluid_atan2(f->tay - f->arc.y, f->tax - f->arc.x);
    const float sweep = blob_wrap(fluid_atan2(f->tby - f->arc.y,
                                         f->tbx - f->arc.x) - a0);
    return sweep != 0.0f ? blob_wrap(fluid_atan2(y - f->arc.y, x - f->arc.x) - a0) /
        sweep : -1.0f;
}

/* Where two circles meet. */
static int blob_circles(float ax, float ay, float ar, float bx, float by,
                        float br, float *out)
{
    const float dx = bx - ax, dy = by - ay;
    const float d = fluid_sqrt(dx * dx + dy * dy);
    float a, h, mx, my;
    if (d < BLOB_EPS || d > ar + br || d < fluid_abs(ar - br)) return 0;
    a = (ar * ar - br * br + d * d) / (2.0f * d);
    h = fluid_sqrt(ar * ar - a * a > 0.0f ? ar * ar - a * a : 0.0f);
    mx = ax + dx * a / d;
    my = ay + dy * a / d;
    out[0] = mx - dy * h / d;
    out[1] = my + dx * h / d;
    out[2] = mx + dy * h / d;
    out[3] = my - dx * h / d;
    return 2;
}

/* Where a circle meets one step of a track. */
static int blob_circleStep(float cx, float cy, float r,
                           const struct blob_step *step, float *out)
{
    float points[4];
    int found, count = 0, i;
    if (!(step->len > 0.0f)) return 0;
    if (!step->line) {
        found = blob_circles(cx, cy, r, step->x, step->y, step->r, points);
        for (i = 0; i < found; ++i) {
            const float u = blob_wrap(fluid_atan2(points[2 * i + 1] - step->y,
                points[2 * i] - step->x) - step->a0);
            if (u >= -BLOB_EPS && u <= HALF_PI + BLOB_EPS) {
                out[2 * count] = points[2 * i];
                out[2 * count + 1] = points[2 * i + 1];
                ++count;
            }
        }
        return count;
    }
    {
        const float ex = step->x1 - step->x0, ey = step->y1 - step->y0;
        const float fx = step->x0 - cx, fy = step->y0 - cy;
        const float a = ex * ex + ey * ey;
        const float b = 2.0f * (fx * ex + fy * ey);
        const float c = fx * fx + fy * fy - r * r;
        const float disc = b * b - 4.0f * a * c;
        float root;
        int k;
        if (disc < 0.0f || a <= 0.0f) return 0;
        root = fluid_sqrt(disc);
        for (k = 0; k < 2; ++k) {
            const float t = k ? (-b + root) / (2.0f * a) : (-b - root) / (2.0f * a);
            if (t < -BLOB_EPS || t > 1.0f + BLOB_EPS) continue;
            out[2 * count] = step->x0 + ex * t;
            out[2 * count + 1] = step->y0 + ey * t;
            ++count;
        }
    }
    return count;
}

static void blob_pushPiece(struct blob_piece piece)
{
    if (scratch.piece_count >= MAX_PIECES) return;
    scratch.pieces[scratch.piece_count++] = piece;
}

static float blob_piecesDistance(const struct Focal_FluidShape *shapes,
                                 unsigned int shape_count,
                                 const struct Focal_FluidNeck *necks,
                                 unsigned int neck_count, float px, float py)
{
    float d = FLUID_INFINITY;
    unsigned int i;
    for (i = 0; i < shape_count; ++i) {
        const struct Focal_FluidBox box = {shapes[i].x, shapes[i].y,
            shapes[i].width, shapes[i].height, shapes[i].radius};
        const float s = Focal_FluidRoundedBox(px, py, box);
        if (s < d) d = s;
    }
    for (i = 0; i < neck_count; ++i) {
        const struct Focal_FluidNeck *neck = &necks[i];
        struct Focal_FluidPoint points[FOCAL_FLUID_BLOB_NECK_POINTS];
        float n;
        unsigned int k;
        for (k = 0; k < neck->point_count; ++k) points[k] = neck->points[k];
        n = Focal_FluidPolygon(px, py, points, neck->point_count);
        for (k = 0; k < neck->point_count; ++k) {
            float disc;
            if (!neck->arc[k]) continue;
            disc = neck->arc_radius[k] -
                blob_dist(px, py, neck->arc_x[k], neck->arc_y[k]);
            if (disc > n) n = disc;
        }
        if (n < d) d = n;
    }
    return d;
}

float Focal_FluidBlobDistance(const struct Focal_FluidBlob *blob,
                              float px, float py)
{
    if (!blob || !blob->shape_count) return FLUID_INFINITY;
    return blob_piecesDistance(blob->shapes, blob->shape_count, blob->necks,
                               blob->neck_count, px, py);
}

/* Whether any other shape covers a point, or a neck does: the earlier shape
 * keeps an edge two shapes share exactly. */
static int blob_covered(const struct Focal_FluidBlob *blob, float x, float y,
                        int self)
{
    unsigned int i;
    for (i = 0; i < scratch.shape_count; ++i) {
        struct Focal_FluidBox box;
        float d;
        if ((int)i == self) continue;
        box = (struct Focal_FluidBox){scratch.shapes[i].x, scratch.shapes[i].y,
            scratch.shapes[i].width, scratch.shapes[i].height,
            scratch.shapes[i].radius};
        d = Focal_FluidRoundedBox(x, y, box);
        if (d < -1e-4f || ((int)i < self && d <= 1e-4f)) return 1;
    }
    return blob_piecesDistance(0, 0, blob->necks, blob->neck_count,
                               x, y) < -1e-4f;
}

static int blob_near(float ax, float ay, float bx, float by)
{
    return fluid_abs(ax - bx) < BLOB_JOIN && fluid_abs(ay - by) < BLOB_JOIN;
}

/* The union's outline as pieces: each shape's track cut where a fillet touches
 * it and where another shape crosses it; a piece is kept when its middle is
 * outside everything else. Each fillet's arc is cut the same way. Upstream's
 * outline(). */
static void blob_outline(const struct Focal_FluidBlob *blob)
{
    const struct Focal_FluidShape *shapes = scratch.shapes;
    unsigned int i, k;
    int n;

    /* A fillet's arc crossing another shape's track or another arc is cut
     * there too: in a crowd one pair's neck can run into a third shape. */
    for (k = 0; k < (unsigned int)scratch.fillet_count; ++k) {
        struct blob_fillet *f = &scratch.fillets[k];
        for (i = 0; i < scratch.shape_count; ++i) {
            const struct blob_track *track = &scratch.tracks[i];
            unsigned int step;
            for (step = 0; step < MAX_STEPS; ++step) {
                float points[4];
                const int found = blob_circleStep(f->arc.x, f->arc.y, f->arc.r,
                    &track->steps[step], points);
                int p;
                for (p = 0; p < found; ++p) {
                    const float u = blob_alongFillet(f, points[2 * p],
                                                     points[2 * p + 1]);
                    if (!(u > 1e-6f && u < 1.0f - 1e-6f)) continue;
                    if (blob_dist(points[2 * p], points[2 * p + 1], f->tax,
                                  f->tay) <= 1e-3f ||
                        blob_dist(points[2 * p], points[2 * p + 1], f->tbx,
                                  f->tby) <= 1e-3f) continue;
                    if (scratch.arc_cut_count[k] < 16)
                        scratch.arc_cuts[k][scratch.arc_cut_count[k]++] = u;
                    if (scratch.track_cut_count[i] < MAX_CUTS) {
                        const unsigned int at = scratch.track_cut_count[i]++;
                        scratch.track_cuts[i][2 * at] = points[2 * p];
                        scratch.track_cuts[i][2 * at + 1] = points[2 * p + 1];
                    }
                }
            }
        }
        for (n = (int)k + 1; n < scratch.fillet_count; ++n) {
            struct blob_fillet *g = &scratch.fillets[n];
            float points[4];
            const int found = blob_circles(f->arc.x, f->arc.y, f->arc.r,
                                           g->arc.x, g->arc.y, g->arc.r, points);
            int p;
            for (p = 0; p < found; ++p) {
                const float uf = blob_alongFillet(f, points[2 * p], points[2 * p + 1]);
                const float ug = blob_alongFillet(g, points[2 * p], points[2 * p + 1]);
                if (!(uf > 1e-6f && uf < 1.0f - 1e-6f)) continue;
                if (!(ug > 1e-6f && ug < 1.0f - 1e-6f)) continue;
                if (blob_dist(points[2 * p], points[2 * p + 1], f->tax,
                              f->tay) <= 1e-3f ||
                    blob_dist(points[2 * p], points[2 * p + 1], f->tbx,
                              f->tby) <= 1e-3f ||
                    blob_dist(points[2 * p], points[2 * p + 1], g->tax,
                              g->tay) <= 1e-3f ||
                    blob_dist(points[2 * p], points[2 * p + 1], g->tbx,
                              g->tby) <= 1e-3f) continue;
                if (scratch.arc_cut_count[k] < 16)
                    scratch.arc_cuts[k][scratch.arc_cut_count[k]++] = uf;
                if (scratch.arc_cut_count[n] < 16)
                    scratch.arc_cuts[n][scratch.arc_cut_count[n]++] = ug;
            }
        }
    }

    /* Each shape's track, cut and kept where it is not covered. */
    for (i = 0; i < scratch.shape_count; ++i) {
        const struct blob_track *track = &scratch.tracks[i];
        float marks[MAX_CUTS + 1];
        float cut_x[MAX_CUTS + 1], cut_y[MAX_CUTS + 1];
        unsigned int count = scratch.track_cut_count[i], m;
        float mx, my;
        if (track->length <= 0.0f) continue;
        if (!count) {
            blob_pointAt(track, 0.0f, &mx, &my);
            if (!blob_covered(blob, mx, my, (int)i)) {
                float s = track->length * 0.5f;
                blob_pointAt(track, s, &mx, &my);
                if (!blob_covered(blob, mx, my, (int)i)) {
                    float sx, sy;
                    blob_pointAt(track, 0.0f, &sx, &sy);
                    blob_pushPiece((struct blob_piece){0, (int)i, 0.0f,
                        track->length, {0, 0, 0}, sx, sy, sx, sy});
                }
            }
            continue;
        }
        for (m = 0; m < count; ++m) {
            const float x = scratch.track_cuts[i][2 * m];
            const float y = scratch.track_cuts[i][2 * m + 1];
            float s = blob_locate(track, x, y);
            unsigned int j = m;
            while (j > 0 && marks[j - 1] > s) {
                marks[j] = marks[j - 1];
                cut_x[j] = cut_x[j - 1];
                cut_y[j] = cut_y[j - 1];
                --j;
            }
            marks[j] = s;
            /* The point at the cut, as the pen will reach it. */
            cut_x[j] = x; cut_y[j] = y;
        }
        {
            unsigned int kept = 0;
            for (m = 0; m < count; ++m) {
                if (kept && marks[m] - marks[kept - 1] <= 1e-6f) continue;
                marks[kept] = marks[m];
                cut_x[kept] = cut_x[m];
                cut_y[kept] = cut_y[m];
                ++kept;
            }
            if (kept > 1 &&
                marks[0] + track->length - marks[kept - 1] <= 1e-6f)
                --kept;
            count = kept;
        }
        for (m = 0; m < count; ++m) {
            const float s0 = marks[m], s1 = m + 1 < count ? marks[m + 1] : marks[0] + track->length;
            float px, py;
            blob_pointAt(track, (s0 + s1) * 0.5f, &px, &py);
            if (blob_covered(blob, px, py, (int)i)) continue;
            blob_pushPiece((struct blob_piece){0, (int)i, s0, s1, {0, 0, 0},
                cut_x[m], cut_y[m],
                m + 1 < count ? cut_x[m + 1] : cut_x[0],
                m + 1 < count ? cut_y[m + 1] : cut_y[0]});
        }
    }

    /* Each fillet arc, cut along its sweep and kept where it is not covered. */
    for (k = 0; k < (unsigned int)scratch.fillet_count; ++k) {
        const struct blob_fillet *f = &scratch.fillets[k];
        const float a0 = fluid_atan2(f->tay - f->arc.y, f->tax - f->arc.x);
        const float sweep = blob_wrap(fluid_atan2(f->tby - f->arc.y,
                                             f->tbx - f->arc.x) - a0);
        float marks[18];
        unsigned int count = scratch.arc_cut_count[k], m;
        unsigned int total = 0;
        for (m = 0; m < count; ++m) {
            const float u = scratch.arc_cuts[k][m];
            unsigned int j = total;
            while (j > 0 && marks[j - 1] > u) { marks[j] = marks[j - 1]; --j; }
            marks[j] = u;
            ++total;
        }
        if (!total) {
            const struct Focal_SinCos middle = Focal_sinCos(a0 + sweep * 0.5f);
            const float px = f->arc.x + f->arc.r * middle.cos;
            const float py = f->arc.y + f->arc.r * middle.sin;
            if (!blob_covered(blob, px, py, -1))
                blob_pushPiece((struct blob_piece){1, (int)k, 0.0f, 1.0f, f->arc,
                    f->tax, f->tay, f->tbx, f->tby});
            continue;
        }
        for (m = 0; m <= total; ++m) {
            const float u0 = m == 0 ? 0.0f : marks[m - 1];
            const float u1 = m < total ? marks[m] : 1.0f;
            if (u1 - u0 <= 1e-6f) continue;
            const struct Focal_SinCos middle = Focal_sinCos(a0 + sweep * (u0 + u1) * 0.5f);
            const float px = f->arc.x + f->arc.r * middle.cos;
            const float py = f->arc.y + f->arc.r * middle.sin;
            if (blob_covered(blob, px, py, -1)) continue;
            const struct Focal_SinCos start = Focal_sinCos(a0 + sweep * u0);
            const struct Focal_SinCos end = Focal_sinCos(a0 + sweep * u1);
            blob_pushPiece((struct blob_piece){1, (int)k, u0, u1, f->arc,
                f->arc.x + f->arc.r * start.cos,
                f->arc.y + f->arc.r * start.sin,
                f->arc.x + f->arc.r * end.cos,
                f->arc.y + f->arc.r * end.sin});
        }
    }
}

static void blob_addTrackCut(unsigned int shape, float x, float y)
{
    unsigned int at;
    if (shape >= scratch.shape_count) return;
    if (scratch.track_cut_count[shape] >= MAX_CUTS) return;
    at = scratch.track_cut_count[shape]++;
    scratch.track_cuts[shape][2 * at] = x;
    scratch.track_cuts[shape][2 * at + 1] = y;
}

/* A loop under construction, as points and the arcs along their edges. */
struct blob_neck {
    float xs[8], ys[8];
    float arc_x[8], arc_y[8], arc_r[8];
    unsigned char has_arc[8];
    unsigned char count;
};

static float blob_area(const struct blob_neck *loop)
{
    float sum = 0.0f;
    unsigned int i;
    for (i = 0; i < loop->count; ++i) {
        const unsigned int j = (i + 1) % loop->count;
        sum += loop->xs[i] * loop->ys[j] - loop->xs[j] * loop->ys[i];
    }
    return sum * 0.5f;
}

static void blob_clockwiseNeck(struct blob_neck *loop)
{
    struct blob_neck out;
    const unsigned int n = loop->count;
    unsigned int k;
    if (blob_area(loop) >= 0.0f) return;
    out = *loop;
    for (k = 0; k < n; ++k) {
        const unsigned int from = (2 * n - 2 - k) % n;
        out.xs[k] = loop->xs[n - 1 - k];
        out.ys[k] = loop->ys[n - 1 - k];
        out.has_arc[k] = loop->has_arc[from];
        out.arc_x[k] = loop->arc_x[from];
        out.arc_y[k] = loop->arc_y[from];
        out.arc_r[k] = loop->arc_r[from];
    }
    *loop = out;
}

static void blob_storeNeck(struct Focal_FluidBlob *blob, const struct blob_neck *loop)
{
    struct Focal_FluidNeck *neck;
    unsigned int i;
    if (blob->neck_count >= FOCAL_FLUID_BLOB_NECKS) return;
    neck = &blob->necks[blob->neck_count++];
    *neck = (struct Focal_FluidNeck){0};
    neck->point_count = loop->count;
    for (i = 0; i < loop->count; ++i) {
        neck->points[i] = (struct Focal_FluidPoint){loop->xs[i], loop->ys[i]};
        neck->arc[i] = loop->has_arc[i];
        neck->arc_x[i] = loop->arc_x[i];
        neck->arc_y[i] = loop->arc_y[i];
        neck->arc_radius[i] = loop->arc_r[i];
    }
}

/* Two shapes melted with fillet radius rho: the fillets, the necks they make,
 * and the points where the outlines cross. Upstream's melt(). */
static void blob_melt(struct Focal_FluidBlob *blob, unsigned int ai,
                      unsigned int bi, float rho)
{
    const struct Focal_FluidShape *a = &scratch.shapes[ai];
    const struct Focal_FluidShape *b = &scratch.shapes[bi];
    const float ax = a->x + a->width * 0.5f, ay = a->y + a->height * 0.5f;
    const float bx = b->x + b->width * 0.5f, by = b->y + b->height * 0.5f;
    const float right = a->x + a->width < b->x + b->width ?
        a->x + a->width : b->x + b->width;
    const float bottom = a->y + a->height < b->y + b->height ?
        a->y + a->height : b->y + b->height;
    const int overlap = (a->x > b->x ? a->x : b->x) < right &&
        (a->y > b->y ? a->y : b->y) < bottom;
    float corners[8];
    float crossings[8];
    struct blob_neck necks[2];
    struct Focal_FluidMelt melts[2];
    struct blob_fillet fillets[4];
    unsigned int neck_count = 0, fillet_count = 0;
    int corner_count = 0, i;

    if (overlap) corner_count = blob_crossings(a, b, 0.0f, corners, 4);
    if (rho > 0.0f) {
        const int found = blob_crossings(a, b, rho, crossings, 4);
        /* A fillet that only grazes a flat side has nothing to fill. */
        for (i = 0; i < found; ++i) {
            float tax, tay, tbx, tby;
            blob_closest(a, crossings[2 * i], crossings[2 * i + 1], &tax, &tay);
            blob_closest(b, crossings[2 * i], crossings[2 * i + 1], &tbx, &tby);
            if (blob_dist(tax, tay, tbx, tby) <= 0.01f) continue;
            fillets[fillet_count++] = (struct blob_fillet){
                {crossings[2 * i], crossings[2 * i + 1], rho}, tax, tay, tbx, tby};
        }
    }
    if (!fillet_count) {
        for (i = 0; i < corner_count; ++i) {
            blob_addTrackCut(ai, corners[2 * i], corners[2 * i + 1]);
            blob_addTrackCut(bi, corners[2 * i], corners[2 * i + 1]);
        }
        return;
    }
    /* Upstream commits the pair only after these early returns: a rejected
     * pair leaves neither fillets nor cuts behind. */
    if (!corner_count && fillet_count != 2) return;
    if (!corner_count &&
        blob_dist(fillets[0].arc.x, fillets[0].arc.y,
                  fillets[1].arc.x, fillets[1].arc.y) - 2.0f * rho < 0.0f)
        return;
    if (scratch.fillet_count + (int)fillet_count > MAX_FILLETS) return;
    {
        const unsigned int first = scratch.fillet_count;
        for (i = 0; i < (int)fillet_count; ++i) {
            scratch.fillets[first + (unsigned int)i] = fillets[i];
            scratch.fillet_shape[first + (unsigned int)i] = (unsigned char)ai;
            scratch.fillet_other[first + (unsigned int)i] = (unsigned char)bi;
            blob_addTrackCut(ai, fillets[i].tax, fillets[i].tay);
            blob_addTrackCut(bi, fillets[i].tbx, fillets[i].tby);
        }
        scratch.fillet_count += (unsigned char)fillet_count;
    }
    for (i = 0; i < corner_count; ++i) {
        blob_addTrackCut(ai, corners[2 * i], corners[2 * i + 1]);
        blob_addTrackCut(bi, corners[2 * i], corners[2 * i + 1]);
    }
    if (!corner_count) {
        const struct blob_fillet *f = &scratch.fillets[scratch.fillet_count - 2];
        const struct blob_fillet *g = &scratch.fillets[scratch.fillet_count - 1];
        const float thickness = blob_dist(f->arc.x, f->arc.y, g->arc.x,
                                          g->arc.y) - 2.0f * rho;
        /* Apart: one neck between the two fillets, closed through both centers
         * so its edges stay inside the shapes. */
        necks[0].count = 6;
        necks[0].xs[0] = f->tax; necks[0].ys[0] = f->tay;
        necks[0].xs[1] = f->tbx; necks[0].ys[1] = f->tby;
        necks[0].xs[2] = bx;    necks[0].ys[2] = by;
        necks[0].xs[3] = g->tbx; necks[0].ys[3] = g->tby;
        necks[0].xs[4] = g->tax; necks[0].ys[4] = g->tay;
        necks[0].xs[5] = ax;    necks[0].ys[5] = ay;
        for (i = 0; i < 6; ++i) necks[0].has_arc[i] = 0;
        necks[0].has_arc[0] = 1;
        necks[0].arc_x[0] = f->arc.x;
        necks[0].arc_y[0] = f->arc.y;
        necks[0].arc_r[0] = f->arc.r;
        necks[0].has_arc[3] = 1;
        necks[0].arc_x[3] = g->arc.x;
        necks[0].arc_y[3] = g->arc.y;
        necks[0].arc_r[3] = g->arc.r;
        blob_clockwiseNeck(&necks[0]);
        melts[0].core[0] = (struct Focal_FluidPoint){f->tax, f->tay};
        melts[0].core[1] = (struct Focal_FluidPoint){f->tbx, f->tby};
        melts[0].core[2] = (struct Focal_FluidPoint){g->tbx, g->tby};
        melts[0].core_count = 3;
        melts[0].strength = thickness / rho < 1.0f ? thickness / rho : 1.0f;
        neck_count = 1;
    } else {
        /* Overlapping: each fillet fills the corner nearest to it. */
        unsigned int fi;
        for (fi = 0; fi < fillet_count && neck_count < 2; ++fi) {
            const struct blob_fillet *f =
                &scratch.fillets[scratch.fillet_count - fillet_count + fi];
            float qx = corners[0], qy = corners[1];
            float best = blob_dist(qx, qy, f->arc.x, f->arc.y);
            int c;
            struct blob_neck *neck = &necks[neck_count];
            for (c = 1; c < corner_count; ++c) {
                const float d = blob_dist(corners[2 * c], corners[2 * c + 1],
                                          f->arc.x, f->arc.y);
                if (d < best) { best = d; qx = corners[2 * c]; qy = corners[2 * c + 1]; }
            }
            neck->count = 5;
            neck->xs[0] = f->tax; neck->ys[0] = f->tay;
            neck->xs[1] = f->tbx; neck->ys[1] = f->tby;
            neck->xs[2] = bx;     neck->ys[2] = by;
            neck->xs[3] = qx;     neck->ys[3] = qy;
            neck->xs[4] = ax;     neck->ys[4] = ay;
            for (i = 0; i < 5; ++i) neck->has_arc[i] = 0;
            neck->has_arc[0] = 1;
            neck->arc_x[0] = f->arc.x;
            neck->arc_y[0] = f->arc.y;
            neck->arc_r[0] = f->arc.r;
            blob_clockwiseNeck(neck);
            melts[neck_count].core[0] = (struct Focal_FluidPoint){f->tax, f->tay};
            melts[neck_count].core[1] = (struct Focal_FluidPoint){f->tbx, f->tby};
            melts[neck_count].core[2] = (struct Focal_FluidPoint){qx, qy};
            melts[neck_count].core_count = 3;
            melts[neck_count].strength = 1.0f;
            ++neck_count;
        }
    }
    for (i = 0; i < (int)neck_count; ++i) {
        blob_storeNeck(blob, &necks[i]);
        if (blob->melt_count < FOCAL_FLUID_BLOB_NECKS)
            blob->melts[blob->melt_count++] = melts[i];
    }
}

static void blob_edgeSegment(struct Focal_FluidBlob *blob, float x0, float y0,
                             float x1, float y1)
{
    struct Focal_FluidEdge *edge;
    const float ex = x1 - x0, ey = y1 - y0;
    const float len = fluid_sqrt(ex * ex + ey * ey);
    const float divisor = len > 0.0f ? len : 1.0f;
    if (blob->edge_count >= FOCAL_FLUID_BLOB_EDGES) return;
    edge = &blob->edges[blob->edge_count++];
    *edge = (struct Focal_FluidEdge){0};
    edge->line = 1;
    edge->x0 = x0;
    edge->y0 = y0;
    edge->ex = ex;
    edge->ey = ey;
    edge->len2 = ex * ex + ey * ey;
    /* Clockwise on screen, the outside is to the left of the direction. */
    edge->nx = ey / divisor;
    edge->ny = -ex / divisor;
}

static void blob_edgeArc(struct Focal_FluidBlob *blob, float cx, float cy,
                         float r, float a, float span, int out)
{
    struct Focal_FluidEdge *edge;
    if (blob->edge_count >= FOCAL_FLUID_BLOB_EDGES) return;
    edge = &blob->edges[blob->edge_count++];
    *edge = (struct Focal_FluidEdge){0};
    edge->line = 0;
    edge->turn = span >= 0.0f ? 1 : 0;
    edge->out = out >= 0 ? 1 : 0;
    edge->cx = cx;
    edge->cy = cy;
    edge->radius = r;
    const struct Focal_SinCos start = Focal_sinCos(a), end = Focal_sinCos(a + span);
    edge->ux0 = start.cos;
    edge->uy0 = start.sin;
    edge->ux1 = end.cos;
    edge->uy1 = end.sin;
}

static void blob_edgePoint(struct Focal_FluidBlob *blob, float x, float y)
{
    if (blob->point_count >= FOCAL_FLUID_BLOB_POINTS) return;
    blob->points[blob->point_count++] = (struct Focal_FluidPoint){x, y};
}

/* Part of a track from s0 to s1 (s1 > s0, at most one lap), as edges. */
static void blob_trackEdges(struct Focal_FluidBlob *blob,
                            const struct blob_track *track, float s0, float s1)
{
    unsigned int lap;
    for (lap = 0; lap < 2; ++lap) {
        unsigned int k;
        const float base = lap ? track->length : 0.0f;
        for (k = 0; k < MAX_STEPS; ++k) {
            const struct blob_step *step = &track->steps[k];
            const float from = (s0 > track->starts[k] + base ?
                s0 : track->starts[k] + base) - track->starts[k] - base;
            const float to = (s1 < track->starts[k] + base + step->len ?
                s1 : track->starts[k] + base + step->len) - track->starts[k] - base;
            float x0, y0, x1, y1;
            if (to - from <= 1e-9f) continue;
            blob_pointOn(step, from, &x0, &y0);
            blob_pointOn(step, to, &x1, &y1);
            blob_edgePoint(blob, x0, y0);
            if (step->line) blob_edgeSegment(blob, x0, y0, x1, y1);
            else blob_edgeArc(blob, step->x, step->y, step->r,
                              step->a0 + from / step->r, (to - from) / step->r, 1);
        }
    }
}

/* Join the kept pieces into closed loops, then write each loop's edges. */
static void blob_emit(struct Focal_FluidBlob *blob)
{
    unsigned char used[MAX_PIECES];
    unsigned int i, count = scratch.piece_count;
    /* Slivers between cuts that nearly coincide only lead chains astray. */
    for (i = 0; i < count; ++i) {
        const struct blob_piece *piece = &scratch.pieces[i];
        const float length = piece->kind == 0 ? piece->s1 - piece->s0 :
            blob_dist(piece->sx, piece->sy, piece->ex, piece->ey);
        used[i] = length < BLOB_JOIN;
    }
    for (i = 0; i < count; ++i) {
        unsigned int loop_index, start;
        float end_x, end_y, start_x, start_y;
        if (used[i]) continue;
        if (blob->loop_count >= FOCAL_FLUID_BLOB_LOOPS) break;
        loop_index = blob->loop_count++;
        blob->loops[loop_index].first_point = blob->point_count;
        blob->loops[loop_index].first_edge = blob->edge_count;
        used[i] = 1;
        start = i;
        end_x = scratch.pieces[i].ex;
        end_y = scratch.pieces[i].ey;
        start_x = scratch.pieces[i].sx;
        start_y = scratch.pieces[i].sy;
        for (;;) {
            const struct blob_piece *piece = &scratch.pieces[start];
            if (piece->kind == 0) {
                blob_trackEdges(blob, &scratch.tracks[piece->shape], piece->s0, piece->s1);
            } else {
                const struct blob_arc *arc = &piece->arc;
                const float a = fluid_atan2(piece->sy - arc->y, piece->sx - arc->x);
                const float span = blob_wrap(fluid_atan2(piece->ey - arc->y,
                                                    piece->ex - arc->x) - a);
                blob_edgePoint(blob, piece->sx, piece->sy);
                blob_edgeArc(blob, arc->x, arc->y, arc->r, a, span, -1);
            }
            {
                unsigned int next = count;
                unsigned int k;
                if (blob_near(end_x, end_y, start_x, start_y)) break;
                for (k = 0; k < count && next == count; ++k) {
                    struct blob_piece *piece = &scratch.pieces[k];
                    if (used[k]) continue;
                    if (blob_near(piece->sx, piece->sy, end_x, end_y)) {
                        next = k;
                    } else if (piece->kind == 1 &&
                               blob_near(piece->ex, piece->ey, end_x, end_y)) {
                        /* An arc runs either way. */
                        float swap = piece->sx;
                        piece->sx = piece->ex;
                        piece->ex = swap;
                        swap = piece->sy;
                        piece->sy = piece->ey;
                        piece->ey = swap;
                        next = k;
                    }
                }
                if (next == count) {
                    /* Nothing closes it: drop the partial loop, as upstream
                     * drops a pocket pairwise fillets do not reach. */
                    blob->point_count = blob->loops[loop_index].first_point;
                    blob->edge_count = blob->loops[loop_index].first_edge;
                    --blob->loop_count;
                    break;
                }
                used[next] = 1;
                start = next;
                end_x = scratch.pieces[next].ex;
                end_y = scratch.pieces[next].ey;
            }
        }
        if (blob->loop_count > loop_index) {
            blob->loops[loop_index].point_count =
                (unsigned short)(blob->point_count - blob->loops[loop_index].first_point);
            blob->loops[loop_index].edge_count =
                (unsigned short)(blob->edge_count - blob->loops[loop_index].first_edge);
        }
    }
}

int Focal_FluidBlobBuild(struct Focal_FluidBlob *blob,
                         const struct Focal_FluidShape *shapes,
                         unsigned int count, float merge)
{
    unsigned int i, j;
    float x0 = FLUID_INFINITY, y0 = FLUID_INFINITY, x1 = -FLUID_INFINITY, y1 = -FLUID_INFINITY;
    if (!blob) return -1;
    *blob = (struct Focal_FluidBlob){0};
    if (count > FOCAL_FLUID_BLOB_SHAPES) return -2;
    if (!count) return 0;
    scratch = (struct blob_scratch){0};
    scratch.rho = merge * 0.5f;
    scratch.shape_count = count;
    for (i = 0; i < count; ++i) {
        struct Focal_FluidShape shape = shapes[i];
        shape.radius = Focal_FluidBlobShapeRadius(&shape);
        if (shape.radius < 0.0f) shape.radius = 0.0f;
        scratch.shapes[i] = shape;
        blob->shapes[i] = shape;
        if (shape.x < x0) x0 = shape.x;
        if (shape.y < y0) y0 = shape.y;
        if (shape.x + shape.width > x1) x1 = shape.x + shape.width;
        if (shape.y + shape.height > y1) y1 = shape.y + shape.height;
        blob_track(&shape, &scratch.tracks[i]);
    }
    blob->shape_count = (unsigned char)count;
    blob->x = x0;
    blob->y = y0;
    blob->width = x1 - x0;
    blob->height = y1 - y0;
    for (i = 0; i < count; ++i) {
        for (j = i + 1; j < count; ++j) {
            const struct Focal_FluidShape *a = &scratch.shapes[i];
            const struct Focal_FluidShape *b = &scratch.shapes[j];
            const float gap_x = (a->x > b->x ? a->x : b->x) -
                (a->x + a->width < b->x + b->width ? a->x + a->width : b->x + b->width);
            const float gap_y = (a->y > b->y ? a->y : b->y) -
                (a->y + a->height < b->y + b->height ? a->y + a->height : b->y + b->height);
            const float dx = gap_x > 0.0f ? gap_x : 0.0f;
            const float dy = gap_y > 0.0f ? gap_y : 0.0f;
            const float reach = merge > BLOB_EPS ? merge : BLOB_EPS;
            if (fluid_sqrt(dx * dx + dy * dy) >= reach) continue;
            blob_melt(blob, i, j, scratch.rho);
        }
    }
    blob_outline(blob);
    blob_emit(blob);
    return 0;
}

unsigned int Focal_FluidBlobEdges(const struct Focal_FluidBlob *blob,
                                  struct Focal_FluidEdge *edges,
                                  unsigned int capacity)
{
    unsigned int i, count;
    if (!blob) return 0;
    count = blob->edge_count;
    if (!edges || !capacity) return count;
    if (count > capacity) count = capacity;
    for (i = 0; i < count; ++i) edges[i] = blob->edges[i];
    return count;
}

void Focal_FluidBlobNearest(const struct Focal_FluidEdge *edges,
                            unsigned int count, float px, float py,
                            struct Focal_FluidNearest *nearest)
{
    float best = FLUID_INFINITY;
    float qx = 0.0f, qy = 0.0f;
    float nx = 0.0f, ny = -1.0f;
    float sx = 0.0f, sy = 0.0f;
    unsigned int i;
    if (!nearest) return;
    for (i = 0; i < count; ++i) {
        const struct Focal_FluidEdge *e = &edges[i];
        /* Up to two candidates per edge: the nearest point on it, or both
         * ends of an arc off its sweep. */
        int candidates = 1, c;
        float d2a = 0.0f, xa = 0.0f, ya = 0.0f, uxa = 0.0f, uya = 0.0f;
        float d2b = FLUID_INFINITY, xb = 0.0f, yb = 0.0f, uxb = 0.0f, uyb = 0.0f;
        if (e->line) {
            float t = e->len2 > 0.0f ?
                ((px - e->x0) * e->ex + (py - e->y0) * e->ey) / e->len2 : 0.0f;
            t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
            xa = e->x0 + e->ex * t;
            ya = e->y0 + e->ey * t;
            d2a = (px - xa) * (px - xa) + (py - ya) * (py - ya);
            uxa = e->nx;
            uya = e->ny;
        } else {
            const float dx = px - e->cx, dy = py - e->cy;
            const float turn = e->turn ? 1.0f : -1.0f;
            const float out = e->out ? 1.0f : -1.0f;
            if ((e->ux0 * dy - e->uy0 * dx) * turn >= 0.0f &&
                (dx * e->uy1 - dy * e->ux1) * turn >= 0.0f) {
                const float dist = fluid_sqrt(dx * dx + dy * dy);
                const float divisor = dist > 0.0f ? dist : 1e-9f;
                const float ux = dx / divisor, uy = dy / divisor;
                xa = e->cx + e->radius * ux;
                ya = e->cy + e->radius * uy;
                d2a = (dist - e->radius) * (dist - e->radius);
                uxa = ux * out;
                uya = uy * out;
            } else {
                candidates = 2;
                xa = e->cx + e->radius * e->ux0;
                ya = e->cy + e->radius * e->uy0;
                d2a = (px - xa) * (px - xa) + (py - ya) * (py - ya);
                uxa = e->ux0 * out;
                uya = e->uy0 * out;
                xb = e->cx + e->radius * e->ux1;
                yb = e->cy + e->radius * e->uy1;
                d2b = (px - xb) * (px - xb) + (py - yb) * (py - yb);
                uxb = e->ux1 * out;
                uyb = e->uy1 * out;
            }
        }
        for (c = 0; c < candidates; ++c) {
            const float d2 = c ? d2b : d2a;
            if (d2 < best - 1e-9f) {
                best = d2;
                qx = c ? xb : xa;
                qy = c ? yb : ya;
                nx = sx = c ? uxb : uxa;
                ny = sy = c ? uyb : uya;
            } else if (d2 <= best + 1e-9f) {
                /* A corner where two edges meet: their normals together tell
                 * inside from out. */
                sx += c ? uxb : uxa;
                sy += c ? uyb : uya;
            }
        }
    }
    nearest->distance = fluid_sqrt(best);
    nearest->normal_x = nx;
    nearest->normal_y = ny;
    nearest->inside = (px - qx) * sx + (py - qy) * sy < 0.0f;
}

unsigned int Focal_FluidBlobLoopCount(const struct Focal_FluidBlob *blob)
{
    return blob ? blob->loop_count : 0;
}

int Focal_FluidBlobLoopIsClockwise(const struct Focal_FluidBlob *blob,
                                   unsigned int loop)
{
    if (!blob || loop >= blob->loop_count) return 0;
    {
        const struct Focal_FluidLoop *l = &blob->loops[loop];
        float sum = 0.0f;
        unsigned int i;
        for (i = 0; i < l->point_count; ++i) {
            const struct Focal_FluidPoint a = blob->points[l->first_point + i];
            const struct Focal_FluidPoint b =
                blob->points[l->first_point + (i + 1) % l->point_count];
            sum += a.x * b.y - b.x * a.y;
        }
        return sum >= 0.0f;
    }
}

unsigned int Focal_FluidBlobLoopPointCount(const struct Focal_FluidBlob *blob,
                                           unsigned int loop)
{
    if (!blob || loop >= blob->loop_count) return 0;
    return blob->loops[loop].point_count;
}

struct Focal_FluidPoint Focal_FluidBlobLoopPoint(const struct Focal_FluidBlob *blob,
                                                 unsigned int loop,
                                                 unsigned int point)
{
    if (!blob || loop >= blob->loop_count ||
        point >= blob->loops[loop].point_count)
        return (struct Focal_FluidPoint){0, 0};
    return blob->points[blob->loops[loop].first_point + point];
}
