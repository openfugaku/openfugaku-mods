/* Convert a closed Blob contour to disjoint trapezoids for renderers.
 * The sweep only visits contour vertices and active sides. A tall straight
 * section takes the same work as a short one. */
#include "Blob.h"

#include "FluidMath.h"
#include <stdint.h>

#define MAX_SIDES 512u
#define MAX_ACTIVE (2u * FOCAL_FLUID_BLOB_EDGES)
#define MIN_TOLERANCE 0.125f

struct side {
    float top, bottom, x, slope;
};

static struct side sides[MAX_SIDES];
static struct Focal_FluidTrapezoid parts[MAX_ACTIVE / 2u];

static int add_side(unsigned int *count, struct Focal_FluidPoint a, struct Focal_FluidPoint b)
{
    if (a.y == b.y) return 0;
    if (*count == MAX_SIDES) return -1;
    if (a.y > b.y) {
        const struct Focal_FluidPoint swap = a;
        a = b;
        b = swap;
    }
    unsigned int i = (*count)++;
    while (i && sides[i - 1].top > a.y) {
        sides[i] = sides[i - 1];
        --i;
    }
    sides[i] = (struct side){a.y, b.y, a.x, (b.x - a.x) / (b.y - a.y)};
    return 0;
}

static struct Focal_FluidPoint point(const struct Focal_FluidEdge *edge,
                                    struct Focal_FluidPoint unit)
{
    return (struct Focal_FluidPoint){
        edge->cx + edge->radius * unit.x, edge->cy + edge->radius * unit.y,
    };
}

static int add_arc(unsigned int *count, const struct Focal_FluidEdge *edge,
                   struct Focal_FluidPoint a, struct Focal_FluidPoint b, float tolerance)
{
    struct Focal_FluidPoint sum = {a.x + b.x, a.y + b.y};
    const float length = fluid_sqrt(sum.x * sum.x + sum.y * sum.y);
    if (edge->radius * (1.0f - length * 0.5f) <= tolerance)
        return add_side(count, point(edge, a), point(edge, b));

    /* For a half turn the endpoints cancel, leaving the sweep direction to
     * pick the perpendicular at the middle. */
    if (length < 1e-5f) {
        const float sign = edge->turn ? 1.0f : -1.0f;
        sum = (struct Focal_FluidPoint){-sign * a.y, sign * a.x};
    } else {
        sum.x /= length;
        sum.y /= length;
    }
    if (add_arc(count, edge, a, sum, tolerance)) return -1;
    return add_arc(count, edge, sum, b, tolerance);
}

static int trace_loop(const struct Focal_FluidEdge *edges, unsigned int count,
                      unsigned int *used, float tolerance)
{
    struct Focal_FluidPoint first = {0}, tail = {0};
    for (unsigned int i = 0; i < count; ++i) {
        const struct Focal_FluidEdge *edge = &edges[i];
        struct Focal_FluidPoint start, end;
        if (edge->line) {
            start = (struct Focal_FluidPoint){edge->x0, edge->y0};
            end = (struct Focal_FluidPoint){edge->x0 + edge->ex, edge->y0 + edge->ey};
            if (add_side(used, start, end)) return -1;
        } else {
            const struct Focal_FluidPoint a = {edge->ux0, edge->uy0};
            const struct Focal_FluidPoint b = {edge->ux1, edge->uy1};
            start = point(edge, a);
            end = point(edge, b);
            if (add_arc(used, edge, a, b, tolerance)) return -1;
        }
        /* The contour builder joins endpoints within a subpixel tolerance;
         * explicitly close these intervals for the parity sweep. */
        if (i && add_side(used, tail, start)) return -1;
        if (!i) first = start;
        tail = end;
    }
    return add_side(used, tail, first);
}

static float x_at(uint16_t i, float y)
{
    const struct side *side = &sides[i];
    return side->x + (y - side->top) * side->slope;
}

int Focal_FluidBlobTessellate(const struct Focal_FluidBlob *blob, float tolerance,
                             Focal_FluidBlobEmit emit, void *context)
{
    unsigned int count = 0, cursor = 0, active = 0;
    uint16_t indices[MAX_ACTIVE];
    if (!blob || !emit) return -1;
    if (!(tolerance >= MIN_TOLERANCE)) tolerance = MIN_TOLERANCE;
    for (unsigned int i = 0; i < blob->loop_count; ++i) {
        const struct Focal_FluidLoop *loop = &blob->loops[i];
        if (trace_loop(&blob->edges[loop->first_edge], loop->edge_count, &count, tolerance))
            return -1;
    }
    if (!count) return 0;

    float y = sides[0].top;
    for (;;) {
        unsigned int keep = 0;
        for (unsigned int i = 0; i < active; ++i)
            if (sides[indices[i]].bottom > y) indices[keep++] = indices[i];
        active = keep;
        while (cursor < count && sides[cursor].top == y) {
            if (active == MAX_ACTIVE) return -1;
            indices[active++] = (uint16_t)cursor++;
        }
        if (active % 2u) return -1;
        if (cursor == count && !active) return 0;

        float next = cursor < count ? sides[cursor].top : FLUID_INFINITY;
        for (unsigned int i = 0; i < active; ++i)
            next = fluid_min(next, sides[indices[i]].bottom);

        /* These sides cannot cross between contour vertices. Sort at the
         * midpoint to break ties where two sides meet at the band boundary. */
        const float middle = y + (next - y) * 0.5f;
        for (unsigned int i = 1; i < active; ++i) {
            const uint16_t index = indices[i];
            const float x = x_at(index, middle);
            unsigned int j = i;
            while (j && x < x_at(indices[j - 1], middle)) {
                indices[j] = indices[j - 1];
                --j;
            }
            indices[j] = index;
        }
        for (unsigned int i = 0; i < active; i += 2) {
            const uint16_t left = indices[i], right = indices[i + 1];
            parts[i / 2] = (struct Focal_FluidTrapezoid){
                x_at(left, y), x_at(right, y), x_at(left, next), x_at(right, next),
            };
        }
        if (emit(context, y, next, parts, active / 2)) return -1;
        y = next;
    }
}
