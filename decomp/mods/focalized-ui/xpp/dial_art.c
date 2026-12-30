/* The camera's dials and levers, drawn from coordinates (dial_art_*.py) by one
 * custom layer: discs, polylines and rim notches with soft edges. Turning is
 * real: every frame draws the shapes at the angle the page's motion holds, so
 * a drawing needs no picture memory and no in-between pictures. */
#include "api.h"
#include "dial_art.h"
#include "focal_layer_gl.h"
#include "focal_layer_layout.h"
#include "x70_gles.h"
#include <string.h>

enum { DIAL_LINE, DIAL_FACE, DIAL_CAP, DIAL_MARK, DIAL_MARK_BRIGHT, DIAL_PAINTS,
       DIAL_RING = DIAL_PAINTS, DIAL_NOTCHES, DIAL_DISC, DIAL_SHAPE };

struct dial_shape {
    unsigned char kind, paint, turns, width; /* width in sub-pixels */
    unsigned short first, count;
    short values[3];
};
struct dial_drawing {
    unsigned short width, height;
    short pivot_x, pivot_y;
    unsigned short first, count;
};
#include XPP_CONTROLS_DIAL_ART

static const unsigned char dial_paints[DIAL_PAINTS][3] = {
    [DIAL_LINE] = {153, 153, 153}, [DIAL_FACE] = {46, 46, 49}, [DIAL_CAP] = {33, 33, 35},
    [DIAL_MARK] = {210, 210, 210}, [DIAL_MARK_BRIGHT] = {255, 255, 255},
};

/* The error stays below 1/100 pixel at the drawings' radii. */
float Focalized_dialSin(float degrees)
{
    float x, square;
    while (degrees > 180.0f) degrees -= 360.0f;
    while (degrees < -180.0f) degrees += 360.0f;
    if (degrees > 90.0f) degrees = 180.0f - degrees;
    if (degrees < -90.0f) degrees = -180.0f - degrees;
    x = degrees * 0.017453293f;
    square = x * x;
    return x * (1.0f + square * (-1.0f / 6 + square * (1.0f / 120 + square *
               (-1.0f / 5040 + square * (1.0f / 362880)))));
}
float Focalized_dialCos(float degrees) { return Focalized_dialSin(degrees + 90.0f); }

/* ---- spans --------------------------------------------------------------- */

#define DIAL_VERTICES 384
#define DIAL_INDICES 1152
struct dial_vertex {
    float x, y;
    unsigned char rgba[4];
};
struct dial_point { float x, y; };

/* A line across a stroke or a face: its points, each with its share of the
 * paint's opacity. Two of them bound a span; the next span shares its last. */
struct dial_edge {
    struct dial_point points[4];
    unsigned int ink[4], count;
};

/* The render task alone draws; off its stack. */
static struct dial_vertex dial_vertices[DIAL_VERTICES];
static unsigned short dial_indices[DIAL_INDICES];
static struct {
    const struct Focal_LayerGLCustomFrame *frame;
    unsigned int vertices, indices;
    int shared; /* the first vertex of `edge`, or -1 */
    struct dial_edge edge;
    unsigned char rgba[4], coarse;
} dial_pen;

static void dial_flush(void)
{
    if (dial_pen.indices)
        gles_draw_elements(GL_TRIANGLES, (int)dial_pen.indices, GL_UNSIGNED_SHORT, dial_indices);
    dial_pen.vertices = dial_pen.indices = 0;
    dial_pen.shared = -1;
}

static struct dial_point dial_on_screen(struct dial_point p)
{
    return (struct dial_point){dial_pen.frame->x + p.x * dial_pen.frame->scale_x,
                               dial_pen.frame->y + p.y * dial_pen.frame->scale_y};
}

/* Whether a span can touch the part of the screen this pass redraws. The
 * driver stalls once its queue holds a whole top view or two, and a key
 * redraws the view for each part it changed. */
static int dial_visible(const struct dial_edge *a, const struct dial_edge *b)
{
    const struct dial_point corner[4] = {dial_on_screen(a->points[0]), dial_on_screen(a->points[a->count - 1u]),
                                         dial_on_screen(b->points[0]), dial_on_screen(b->points[b->count - 1u])};
    const short *clip = dial_pen.frame->scissor;
    unsigned int i, left = 0, right = 0, above = 0, below = 0;
    for (i = 0; i < 4; ++i) {
        left += corner[i].x <= clip[0];
        right += corner[i].x >= clip[2];
        above += corner[i].y <= clip[1];
        below += corner[i].y >= clip[3];
    }
    return left < 4 && right < 4 && above < 4 && below < 4;
}

static unsigned int dial_put(const struct dial_edge *edge)
{
    const unsigned int first = dial_pen.vertices;
    unsigned int i;
    for (i = 0; i < edge->count; ++i) {
        struct dial_vertex *out = &dial_vertices[dial_pen.vertices++];
        const struct dial_point at = dial_on_screen(edge->points[i]);
        out->x = at.x;
        out->y = at.y;
        memcpy(out->rgba, dial_pen.rgba, 3);
        out->rgba[3] = (unsigned char)((unsigned int)dial_pen.rgba[3] * edge->ink[i] / 255u);
    }
    return first;
}

static void dial_span(const struct dial_edge *a, const struct dial_edge *b)
{
    unsigned int from, to, i;
    if (!dial_visible(a, b)) return;
    if (dial_pen.vertices + a->count + b->count > DIAL_VERTICES ||
        dial_pen.indices + 6u * (b->count - 1u) > DIAL_INDICES) dial_flush();
    from = dial_pen.shared >= 0 && !memcmp(&dial_pen.edge, a, sizeof *a) ? (unsigned int)dial_pen.shared : dial_put(a);
    to = dial_put(b);
    dial_pen.shared = (int)to;
    dial_pen.edge = *b;
    for (i = 0; i + 1u < b->count; ++i) {
        const unsigned short quad[6] = {from + i, to + i, to + i + 1u, from + i, to + i + 1u, from + i + 1u};
        memcpy(&dial_indices[dial_pen.indices], quad, sizeof quad);
        dial_pen.indices += 6;
    }
}

static void dial_ink(unsigned int paint)
{
    memcpy(dial_pen.rgba, dial_paints[paint], 3);
    dial_pen.rgba[3] = (unsigned char)(255.0f * dial_pen.frame->opacity);
    dial_pen.shared = -1;
}

static float dial_root(float square)
{
    /* Two Newton steps from the exponent-halving estimate: 1/5000 at worst. */
    union { float f; unsigned int u; } guess = {.f = square};
    if (square <= 0.0f) return 0.0f;
    guess.u = 532487669u + (guess.u >> 1);
    guess.f = 0.5f * (guess.f + square / guess.f);
    return 0.5f * (guess.f + square / guess.f);
}

static struct dial_point dial_away(struct dial_point p, struct dial_point normal, float by)
{ return (struct dial_point){p.x + normal.x * by, p.y + normal.y * by}; }

/* Across a stroke at `p`: solid inside, one pixel of falling opacity along
 * either side. While the page slides, hard sides: a third of the quads. */
static struct dial_edge dial_side(struct dial_point p, struct dial_point normal, float width)
{
    const float half = width * 0.5f, inner = half > 0.5f ? half - 0.5f : 0.0f;
    const unsigned int solid = width >= 1.0f ? 255u : (unsigned int)(255.0f * width);
    struct dial_edge edge = {.count = 0};
    if (dial_pen.coarse) {
        edge.ink[0] = edge.ink[1] = solid;
        edge.points[0] = dial_away(p, normal, half);
        edge.points[1] = dial_away(p, normal, -half);
        edge.count = 2;
        return edge;
    }
    edge.points[edge.count++] = dial_away(p, normal, inner + 1.0f);
    edge.ink[edge.count] = solid;
    edge.points[edge.count++] = dial_away(p, normal, inner);
    if (inner > 0.0f) {
        edge.ink[edge.count] = solid;
        edge.points[edge.count++] = dial_away(p, normal, -inner);
    }
    edge.points[edge.count++] = dial_away(p, normal, -inner - 1.0f);
    return edge;
}

static void dial_stroke(struct dial_point a, struct dial_point na, struct dial_point b, struct dial_point nb,
                        float width)
{
    const struct dial_edge from = dial_side(a, na, width), to = dial_side(b, nb, width);
    dial_span(&from, &to);
}

/* From a face's middle to its rim, `soft` with the rim's falling opacity. */
static struct dial_edge dial_spoke(struct dial_point centre, struct dial_point rim, struct dial_point outside, int soft)
{ return (struct dial_edge){{centre, rim, outside}, {255, 255, 0}, soft ? 3 : 2}; }

static struct dial_point dial_normal(struct dial_point a, struct dial_point b)
{
    const float dx = b.x - a.x, dy = b.y - a.y, length = dial_root(dx * dx + dy * dy);
    return length > 0.0f ? (struct dial_point){-dy / length, dx / length} : (struct dial_point){0, 0};
}

/* The side of a corner both its strokes share. */
static struct dial_point dial_mitre(struct dial_point m, struct dial_point n)
{
    const struct dial_point sum = {m.x + n.x, m.y + n.y};
    const float square = sum.x * sum.x + sum.y * sum.y;
    if (square < 0.5f) return n; /* sharper than 140 degrees: leave it open */
    return (struct dial_point){sum.x * 2.0f / square, sum.y * 2.0f / square};
}

/* ---- the shapes --------------------------------------------------------- */

struct dial_place { float sine, cosine, pivot_x, pivot_y; };

static struct dial_point dial_at(const struct dial_place *place, float x, float y)
{
    x -= place->pivot_x;
    y -= place->pivot_y;
    return (struct dial_point){place->pivot_x + x * place->cosine - y * place->sine,
                               place->pivot_y + x * place->sine + y * place->cosine};
}

static struct dial_point dial_point_of(const struct dial_place *place, unsigned int index)
{
    const float unit = 1.0f / DIAL_ART_UNIT;
    return dial_at(place, dial_points[index][0] * unit, dial_points[index][1] * unit);
}

static void dial_polyline(const struct dial_place *place, const struct dial_shape *shape, float width)
{
    const unsigned int last = shape->first + shape->count - 1u;
    if (dial_pen.coarse) {
        /* While the page slides: every other point, each piece on its own. */
        struct dial_point from = dial_point_of(place, shape->first);
        unsigned int at = shape->first;
        while (at < last) {
            at = shape->count > 8u && at + 2u <= last ? at + 2u : at + 1u;
            const struct dial_point to = dial_point_of(place, at), side = dial_normal(from, to);
            dial_stroke(from, side, to, side, width);
            from = to;
        }
        return;
    }
    const int closed = dial_points[shape->first][0] == dial_points[last][0] &&
                       dial_points[shape->first][1] == dial_points[last][1];
    struct dial_point a = dial_point_of(place, shape->first), b = dial_point_of(place, shape->first + 1u);
    struct dial_point side = dial_normal(a, b), at_a = side;
    unsigned int i;
    if (closed) at_a = dial_mitre(dial_normal(dial_point_of(place, last - 1u), a), side);
    const struct dial_point first = at_a;
    for (i = shape->first + 1u; i <= last; ++i) {
        struct dial_point c = b, next = side, at_b = side;
        if (i < last) {
            c = dial_point_of(place, i + 1u);
            next = dial_normal(b, c);
            at_b = dial_mitre(side, next);
        } else if (closed) at_b = first;
        dial_stroke(a, at_a, b, at_b, width);
        /* An open corner starts again on its own side. */
        at_a = i < last && at_b.x == next.x && at_b.y == next.y ? next : at_b;
        a = b; b = c; side = next;
    }
}

/* Points around a circle by repeated turning: one sine for each circle. */
struct dial_spin { float x, y, sine, cosine; };
static struct dial_spin dial_spin(float degrees, float step)
{
    return (struct dial_spin){Focalized_dialCos(degrees), Focalized_dialSin(degrees),
                              Focalized_dialSin(step), Focalized_dialCos(step)};
}
static struct dial_point dial_spin_next(struct dial_spin *spin)
{
    const struct dial_point now = {spin->x, spin->y};
    spin->x = now.x * spin->cosine - now.y * spin->sine;
    spin->y = now.x * spin->sine + now.y * spin->cosine;
    return now;
}
static unsigned int dial_sides(float radius)
{ return radius > 100.0f ? 72u : radius > 45.0f ? 48u : radius > 20.0f ? 24u : radius > 8.0f ? 16u : 12u; }

/* A disc is hard-edged under its own ring, a dot soft. */
enum { DIAL_ROUND_RING, DIAL_ROUND_DISC, DIAL_ROUND_DOT };
static void dial_round(struct dial_point centre, float radius, float width, int kind)
{
    const unsigned int sides = dial_pen.coarse ? dial_sides(radius) / 2u : dial_sides(radius);
    struct dial_spin spin = dial_spin(0.0f, 360.0f / (float)sides);
    struct dial_point a = dial_spin_next(&spin);
    unsigned int i;
    for (i = 0; i < sides; ++i) {
        const struct dial_point b = dial_spin_next(&spin);
        if (kind != DIAL_ROUND_RING) {
            const struct dial_edge from = dial_spoke(centre, dial_away(centre, a, radius - 0.5f),
                                                     dial_away(centre, a, radius + 0.5f), kind == DIAL_ROUND_DOT),
                                   to = dial_spoke(centre, dial_away(centre, b, radius - 0.5f),
                                                   dial_away(centre, b, radius + 0.5f), kind == DIAL_ROUND_DOT);
            dial_span(&from, &to);
        } else dial_stroke(dial_away(centre, a, radius), a, dial_away(centre, b, radius), b, width);
        a = b;
    }
}

static void dial_shape_draw(const struct dial_shape *shape, const struct dial_place *place, float turn)
{
    const float unit = 1.0f / DIAL_ART_UNIT, width = shape->width * unit;
    const struct dial_point centre = dial_point_of(place, shape->first);
    unsigned int i;
    dial_ink(shape->paint);
    switch (shape->kind) {
    case DIAL_LINE:
        dial_polyline(place, shape, width);
        break;
    case DIAL_RING:
    case DIAL_DISC:
        dial_round(centre, shape->values[0] * unit, width, shape->kind == DIAL_DISC ? DIAL_ROUND_DISC : DIAL_ROUND_RING);
        break;
    case DIAL_NOTCHES: {
        if (dial_pen.coarse) break;
        const float inner = shape->values[0] * unit, outer = shape->values[1] * unit;
        struct dial_spin spin = dial_spin(turn, 360.0f / (float)shape->values[2]);
        for (i = 0; i < (unsigned int)shape->values[2]; ++i) {
            const struct dial_point out = dial_spin_next(&spin), side = {-out.y, out.x};
            dial_stroke(dial_away(centre, out, inner), side, dial_away(centre, out, outer), side, width);
        }
        break;
    }
    case DIAL_SHAPE:
        for (i = 1; i + 1u < shape->count; ++i) {
            const struct dial_edge from = dial_spoke(centre, dial_point_of(place, shape->first + i), centre, 0),
                                   to = dial_spoke(centre, dial_point_of(place, shape->first + i + 1u), centre, 0);
            dial_span(&from, &to);
        }
        break;
    }
}

static void dial_mark_draw(const struct Focalized_DialMark *mark, const struct dial_drawing *drawing, float turn)
{
    const float degrees = mark->sixteenths / 16.0f + turn;
    const struct dial_point centre = {drawing->pivot_x, drawing->pivot_y};
    const struct dial_point out = {Focalized_dialSin(degrees), -Focalized_dialCos(degrees)}, side = {-out.y, out.x};
    dial_ink(mark->bright ? DIAL_MARK_BRIGHT : DIAL_MARK);
    if (mark->kind == DIAL_MARK_DOT) dial_round(dial_away(centre, out, 128.0f), 3.0f, 0.0f, DIAL_ROUND_DOT);
    else dial_stroke(dial_away(centre, out, mark->kind == DIAL_MARK_LINE ? 113.0f : 117.5f), side,
                     dial_away(centre, out, 122.5f), side, mark->kind == DIAL_MARK_LINE ? 3.25f : 2.75f);
}

static int dial_draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    static const struct dial_place still = {0.0f, 1.0f, 0.0f, 0.0f};
    struct Focalized_DialArt art;
    unsigned int i;
    (void)context;
    if (!frame->payload || frame->payload_size != sizeof art) return 0;
    memcpy(&art, frame->payload, sizeof art);
    if (art.drawing >= sizeof dial_drawings / sizeof dial_drawings[0] || art.mark_count > DIAL_ART_MARKS) return 0;
    const struct dial_drawing *drawing = &dial_drawings[art.drawing];
    const float turn = art.turn ? *art.turn : 0.0f;
    const struct dial_place turned = {Focalized_dialSin(turn), Focalized_dialCos(turn),
                                      drawing->pivot_x, drawing->pivot_y};
    dial_pen.frame = frame;
    dial_pen.coarse = art.rest_x > 0 && (frame->x > art.rest_x + 0.5f || frame->x < art.rest_x - 0.5f);
    dial_pen.vertices = dial_pen.indices = 0;
    dial_pen.shared = -1;
    gles_disable(GL_TEXTURE_2D);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable_client_state(GL_COLOR_ARRAY);
    gles_enable(GL_BLEND);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gles_vertex_pointer(2, GL_FLOAT, sizeof(struct dial_vertex), &dial_vertices[0].x);
    gles_color_pointer(4, GL_UNSIGNED_BYTE, sizeof(struct dial_vertex), dial_vertices[0].rgba);
    for (i = 0; i < drawing->count; ++i) {
        const struct dial_shape *shape = &dial_shapes[drawing->first + i];
        dial_shape_draw(shape, shape->turns ? &turned : &still, shape->turns ? turn : 0.0f);
    }
    for (i = 0; i < art.mark_count; ++i) dial_mark_draw(&art.marks[i], drawing, turn);
    dial_flush();
    return 0;
}

void Focalized_DialArt(Clay_ElementId id, const struct Focalized_DialArt *art, float x, float y)
{
    static int drawer;
    void *payload, *custom;
    if (!drawer) drawer = Focal_LayerGL_registerEnabledCustom(&(struct Focal_LayerGLCustom){.draw = dial_draw});
    if (drawer < 1 || !(custom = Focal_LayerLayout_customAllocate((uint32_t)drawer, sizeof *art, &payload))) return;
    memcpy(payload, art, sizeof *art);
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(dial_drawings[art->drawing].width),
                              CLAY_SIZING_FIXED(dial_drawings[art->drawing].height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
        .custom = {.customData = custom},
    }) {}
}
