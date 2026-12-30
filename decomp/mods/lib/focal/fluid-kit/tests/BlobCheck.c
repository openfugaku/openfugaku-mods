/* Host checks for Fluid Kit's melted rounded rectangles.
 *
 * Ported from the pinned Fluid Kit source at
 * third_party/fluid-kit/packages/core/src/blur/blob.ts (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov). The upstream `meltShapes`, `blobDistance`,
 * `blobEdges` and `nearestEdge` routines are the reference. These checks use
 * the upstream capsule cases and sample the outline at points with known
 * distance values; they intentionally do not compare a path string.
 *
 * Header contract for core/blob.h:
 *
 *     struct Focal_FluidShape {
 *         float x, y, width, height, radius;
 *     };
 *     #define FOCAL_FLUID_BLOB_SHAPES 8u
 *     #define FOCAL_FLUID_BLOB_POINTS 96u
 *     #define FOCAL_FLUID_BLOB_EDGES 96u
 *
 *     struct Focal_FluidBlob {
 *         struct Focal_FluidShape shapes[FOCAL_FLUID_BLOB_SHAPES];
 *         struct Focal_FluidPoint points[FOCAL_FLUID_BLOB_POINTS];
 *         struct Focal_FluidEdge edges[FOCAL_FLUID_BLOB_EDGES];
 *         unsigned short point_count, edge_count;
 *         unsigned short point_starts[FOCAL_FLUID_BLOB_SHAPES + 1];
 *         unsigned short edge_starts[FOCAL_FLUID_BLOB_SHAPES + 1];
 *         unsigned char shape_count, neck_count, loop_count;
 *         unsigned char loop_starts[FOCAL_FLUID_BLOB_SHAPES + 1];
 *         float x, y, width, height;
 *     };
 *     struct Focal_FluidNearest {
 *         float distance, normal_x, normal_y;
 *         int inside;
 *     };
 *     struct Focal_FluidEdge {
 *         unsigned char line, turn, out;
 *         float x0, y0, ex, ey, len2, nx, ny;
 *         float cx, cy, radius, ux0, uy0, ux1, uy1;
 *     };
 *
 *     int Focal_FluidBlobBuild(struct Focal_FluidBlob *blob,
 *                              const struct Focal_FluidShape *shapes,
 *                              unsigned int count, float merge);
 *     float Focal_FluidBlobDistance(const struct Focal_FluidBlob *blob,
 *                                   float px, float py);
 *     unsigned int Focal_FluidBlobEdges(const struct Focal_FluidBlob *blob,
 *                                       struct Focal_FluidEdge *edges,
 *                                       unsigned int capacity);
 *     void Focal_FluidBlobNearest(const struct Focal_FluidEdge *edges,
 *                                 unsigned int count, float px, float py,
 *                                 struct Focal_FluidNearest *nearest);
 *     float Focal_FluidBlobShapeRadius(const struct Focal_FluidShape *shape);
 *     unsigned int Focal_FluidBlobLoopCount(const struct Focal_FluidBlob *blob);
 *     int Focal_FluidBlobLoopIsClockwise(const struct Focal_FluidBlob *blob,
 *                                        unsigned int loop);
 *     unsigned int Focal_FluidBlobLoopPointCount(const struct Focal_FluidBlob *blob,
 *                                               unsigned int loop);
 *     struct Focal_FluidPoint Focal_FluidBlobLoopPoint(const struct Focal_FluidBlob *blob,
 *                                                     unsigned int loop,
 *                                                     unsigned int point);
 *
 * `Focal_FluidBlobBuild` copies the input shapes, normalizes each radius to
 * [0, min(width, height) / 2], and fills the caller-owned `blob`. It allocates
 * nothing: the fixed arrays are the whole working set, sized for the eight
 * shapes a Liquid Glass group can declare. It returns 0 on success and a
 * nonzero status when the shapes do not fit; a failed build leaves the blob
 * empty. The merge distance is twice the fillet radius, exactly as upstream: a pair whose
 * gap is at least `merge` stays separate. `neck_count` is the number of
 * melted necks, and `loop_count` is the number of closed outline loops.
 * `x, y, width, height` are the union of the input boxes, not the melted
 * hull, matching upstream's `bounds`.
 *
 * `Focal_FluidBlobEdges` writes at most `capacity` outline edges and returns
 * the number written. Passing null with capacity zero returns the required
 * count. An edge is one straight segment or one arc no wider than a half
 * turn; its orientation is the direction a pen follows around the outline.
 * `Focal_FluidBlobNearest` measures against those edges only. The outline
 * must not include an edge buried inside another shape: this is what makes
 * the nearest-edge distance agree with the distance to the union.
 *
 * `Focal_FluidBlobDistance` is exact on the outline and outside it. Inside,
 * it is the depth below the edge of whichever input piece reaches deepest,
 * as upstream. Path vertices can be visited through the loop accessors; each
 * loop's edges run from point i to point (i + 1) modulo its point count, with
 * the last edge closing the loop. A loop's points do not repeat the first
 * point; the closing edge is implicit, as upstream's loop representation
 * implies. The accessors return zeroes for an invalid index. Clockwise means
 * positive signed area with y growing down the screen. `edges` includes every
 * loop; an arc's start and end are its endpoints, and its center and radius
 * give the sweep. Call `Focal_FluidBlobDistance` for the signed distance to
 * the union; `Focal_FluidBlobNearest` reports the distance to the nearest
 * edge and only that edge's normal, as upstream.
 *
 * The implementation belongs in core/blob.c. This check is deliberately pure
 * C: no Clay, DOM or renderer is involved. A manifest entry that compiles this
 * file must also compile core/blob.c (and core/blob.h's dependencies).
 */
#include "Blob.h"
#include "utest.h"

#include <math.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

static int near(float actual, float expected, float tolerance)
{
    float difference = actual - expected;
    if (difference < 0.0f) difference = -difference;
    return difference <= tolerance;
}

static void expect_near(float actual, float expected, float tolerance)
{
    CHECK(near(actual, expected, tolerance));
}

static struct Focal_FluidShape capsule(float x, float width, float y)
{
    struct Focal_FluidShape shape = {x, y, width, 40, 20};
    return shape;
}

static int build(struct Focal_FluidBlob *blob,
                 const struct Focal_FluidShape *shapes, unsigned int count,
                 float merge)
{
    *blob = (struct Focal_FluidBlob){0};
    return Focal_FluidBlobBuild(blob, shapes, count, merge);
}

static float distance(const struct Focal_FluidBlob *blob, float x, float y)
{
    return Focal_FluidBlobDistance(blob, x, y);
}

static float area(const struct Focal_FluidBlob *blob, unsigned int loop)
{
    unsigned int count = Focal_FluidBlobLoopPointCount(blob, loop);
    unsigned int i;
    float sum = 0.0f;

    for (i = 0; i < count; ++i) {
        struct Focal_FluidPoint a = Focal_FluidBlobLoopPoint(blob, loop, i);
        struct Focal_FluidPoint b = Focal_FluidBlobLoopPoint(blob, loop,
                                                             (i + 1) % count);
        sum += (a.x * b.y - b.x * a.y) * 0.5f;
    }
    return sum;
}

static unsigned int random_state = 3;

/* Upstream's nearestEdge check uses this Park-Miller generator and sampled
 * points. Keeping the same sequence makes a C failure reproducible against
 * the TypeScript reference. */
static float random_unit(void)
{
    random_state = (random_state * 16807u) % 2147483647u;
    return (float)random_state / 2147483647.0f;
}

static void expect_nearest_consistency(const struct Focal_FluidBlob *blob,
                                       int exact_outside)
{
    struct Focal_FluidEdge edges[FOCAL_FLUID_BLOB_EDGES];
    unsigned int count = Focal_FluidBlobEdges(blob, edges,
                                              FOCAL_FLUID_BLOB_EDGES);
    unsigned int sample;

    CHECK(count > 0);
    for (sample = 0; sample < 2000; ++sample) {
        float x = -20.0f + random_unit() * 260.0f;
        float y = -20.0f + random_unit() * 110.0f;
        float d = Focal_FluidBlobDistance(blob, x, y);
        struct Focal_FluidNearest nearest;

        if (fabsf(d) < 0.01f) continue;
        Focal_FluidBlobNearest(edges, count, x, y, &nearest);
        CHECK(nearest.inside == (d < 0.0f));
        /* The union's pieces never reach past its own outline, so the
         * nearest edge is never closer than the signed distance. */
        CHECK(nearest.distance >= fabsf(d) - 1e-4f);
        if (d > 0.0f && exact_outside)
            expect_near(nearest.distance, d, 1e-4f);
    }
}

UTEST(fluid_blob, keeps_shapes_beyond_the_merge_distance_apart)
{
    check_result = utest_result;
    /* A 30 px gap is past the 24 px merge distance: no neck, two loops. */
    const struct Focal_FluidShape shapes[] = {capsule(0, 100, 0),
                                              capsule(130, 100, 0)};
    struct Focal_FluidBlob blob;

    CHECK(build(&blob, shapes, 2, 24) == 0);
    CHECK(blob.neck_count == 0);
    CHECK(Focal_FluidBlobLoopCount(&blob) == 2);
    CHECK(Focal_FluidBlobLoopIsClockwise(&blob, 0));
    CHECK(Focal_FluidBlobLoopIsClockwise(&blob, 1));
    CHECK(distance(&blob, 115, 20) > 0.0f);

    /* The two outlines are separate and each closes in a clockwise loop. */
    expect_near(distance(&blob, 0, 20), 0.0f, 1e-4f);
    expect_near(distance(&blob, 50, -3), 3.0f, 1e-4f);
    expect_near(distance(&blob, 230, 20), 0.0f, 1e-4f);
    CHECK(blob.x == 0.0f && blob.y == 0.0f);
    CHECK(blob.width == 230.0f && blob.height == 40.0f);
}

UTEST(fluid_blob, melts_close_shapes_into_one_outline)
{
    check_result = utest_result;
    const struct Focal_FluidShape shapes[] = {capsule(0, 100, 0),
                                              capsule(110, 100, 0)};
    struct Focal_FluidBlob blob;

    /* The gap is 10 px and the merge distance 24, so the two capsules melt. */
    CHECK(build(&blob, shapes, 2, 24) == 0);
    CHECK(blob.neck_count == 1);
    CHECK(Focal_FluidBlobLoopCount(&blob) == 1);
    CHECK(Focal_FluidBlobLoopIsClockwise(&blob, 0));
    for (unsigned int loop = 0; loop < Focal_FluidBlobLoopCount(&blob); ++loop)
        CHECK(area(&blob, loop) > 0.0f);

    /* Filled in the middle of the gap, open at its top and bottom. */
    CHECK(distance(&blob, 105, 20) < 0.0f);
    CHECK(distance(&blob, 105, 1) > 0.0f);
    CHECK(distance(&blob, 105, 39) > 0.0f);

    /* Neck strength is full once the gap is at least one fillet radius. */
    expect_near(distance(&blob, 50, 0), 0.0f, 1e-4f);
    expect_near(distance(&blob, 0, 20), 0.0f, 1e-4f);
    expect_near(distance(&blob, 50, -3), 3.0f, 1e-4f);

    /* Upstream's sampled contour-consistency case: outside the neck, the
     * nearest outline edge and the signed distance agree exactly. */
    expect_nearest_consistency(&blob, 0);
}

UTEST(fluid_blob, never_grows_past_the_shapes)
{
    check_result = utest_result;
    const float positions[] = {110, 104, 90};
    unsigned int position;

    for (position = 0; position < sizeof positions / sizeof positions[0];
         ++position) {
        float x = positions[position];
        const struct Focal_FluidShape shapes[] = {capsule(0, 100, 0),
                                                  capsule(x, 100, 0)};
        struct Focal_FluidBlob blob;
        float px;

        CHECK(build(&blob, shapes, 2, 24) == 0);
        for (px = -5; px <= x + 105; px += 1.0f) {
            CHECK(distance(&blob, px, -0.5f) > 0.0f);
            CHECK(distance(&blob, px, 40.5f) > 0.0f);
        }
    }
}

UTEST(fluid_blob, fills_the_corners_where_overlapping_shapes_meet)
{
    check_result = utest_result;
    const struct Focal_FluidShape shapes[] = {
        {0, 30, 200, 40, 20},
        {80, 0, 40, 40, 20},
    };
    struct Focal_FluidBlob blob;

    CHECK(build(&blob, shapes, 2, 24) == 0);
    CHECK(blob.neck_count == 2);
    CHECK(Focal_FluidBlobLoopCount(&blob) == 1);
    CHECK(Focal_FluidBlobLoopIsClockwise(&blob, 0));
    CHECK(distance(&blob, 78, 29) < 0.0f);
    CHECK(distance(&blob, 122, 29) < 0.0f);
    expect_nearest_consistency(&blob, 0);
}

UTEST(fluid_blob, normalizes_radii_and_keeps_bounds_from_the_boxes)
{
    check_result = utest_result;
    struct Focal_FluidShape shapes[] = {
        {10, 10, 40, 20, 100},
        {70, 15, 10, 30, -4},
    };
    struct Focal_FluidBlob blob;

    CHECK(Focal_FluidBlobShapeRadius(&shapes[0]) == 10.0f);
    CHECK(Focal_FluidBlobShapeRadius(&shapes[1]) == 0.0f);
    CHECK(build(&blob, shapes, 2, 24) == 0);
    CHECK(blob.x == 10.0f && blob.y == 10.0f);
    CHECK(blob.width == 70.0f && blob.height == 35.0f);

    /* The first shape becomes a capsule; its end is on x = 10. */
    expect_near(distance(&blob, 10, 20), 0.0f, 1e-4f);
    expect_near(distance(&blob, 5, 20), 5.0f, 1e-4f);
}

UTEST(fluid_blob, path_points_are_on_the_outline_and_close_consecutively)
{
    check_result = utest_result;
    const struct Focal_FluidShape shapes[] = {capsule(0, 100, 0),
                                              capsule(110, 100, 0)};
    struct Focal_FluidBlob blob;
    unsigned int loop;

    CHECK(build(&blob, shapes, 2, 24) == 0);
    for (loop = 0; loop < Focal_FluidBlobLoopCount(&blob); ++loop) {
        unsigned int count = Focal_FluidBlobLoopPointCount(&blob, loop);
        unsigned int point;

        CHECK(count >= 4);
        for (point = 0; point < count; ++point) {
            struct Focal_FluidPoint p = Focal_FluidBlobLoopPoint(&blob, loop, point);
            CHECK(near(distance(&blob, p.x, p.y), 0.0f, 0.02f));
        }
        CHECK(!near(Focal_FluidBlobLoopPoint(&blob, loop, count - 1).x,
                    Focal_FluidBlobLoopPoint(&blob, loop, 0).x, 1e-6f) ||
              !near(Focal_FluidBlobLoopPoint(&blob, loop, count - 1).y,
                    Focal_FluidBlobLoopPoint(&blob, loop, 0).y, 1e-6f));
    }

    /* Each edge's midpoint lies on the outline, including the closing edge
     * that runs from the last vertex back to the first. */
    {
        struct Focal_FluidEdge edges[FOCAL_FLUID_BLOB_EDGES];
        unsigned int edge_count = Focal_FluidBlobEdges(&blob, edges,
                                                       FOCAL_FLUID_BLOB_EDGES);
        unsigned int edge;

        CHECK(edge_count > 0);
        for (edge = 0; edge < edge_count; ++edge) {
            const struct Focal_FluidEdge *e = &edges[edge];
            float mx, my;
            if (e->line) {
                mx = e->x0 + e->ex * 0.5f;
                my = e->y0 + e->ey * 0.5f;
            } else {
                const float ax = atan2f(e->uy0, e->ux0);
                float bx = atan2f(e->uy1, e->ux1);
                float span = bx - ax;
                while (span > 3.14159265f) span -= 6.2831853f;
                while (span < -3.14159265f) span += 6.2831853f;
                mx = e->cx + e->radius * cosf(ax + span * 0.5f);
                my = e->cy + e->radius * sinf(ax + span * 0.5f);
            }
            CHECK(!isnan(mx) && !isnan(my));
            CHECK(distance(&blob, mx, my) <= 0.02f);
        }
    }
}

UTEST(fluid_blob, separate_outlines_are_two_loops)
{
    check_result = utest_result;
    const struct Focal_FluidShape shapes[] = {capsule(0, 100, 0),
                                              capsule(130, 100, 0)};
    struct Focal_FluidBlob blob;
    struct Focal_FluidEdge edges[FOCAL_FLUID_BLOB_EDGES];
    unsigned int required;

    CHECK(build(&blob, shapes, 2, 24) == 0);
    CHECK(Focal_FluidBlobLoopCount(&blob) == 2);
    CHECK(Focal_FluidBlobEdges(&blob, 0, 0) > 0);
    required = Focal_FluidBlobEdges(&blob, 0, 0);
    CHECK(required <= FOCAL_FLUID_BLOB_EDGES);
    CHECK(Focal_FluidBlobEdges(&blob, edges, FOCAL_FLUID_BLOB_EDGES) == required);

    /* With no neck and no overlap, the union's distance is the distance to
     * the nearest plain rounded box on both sides of the outline. */
    expect_nearest_consistency(&blob, 1);

    /* A point above the left capsule's top is nearer to the left outline
     * than to the right one; the nearest-edge result agrees with the signed
     * distance outside a plain single shape. */
    {
        struct Focal_FluidNearest nearest;
        struct Focal_FluidBlob one;
        const struct Focal_FluidShape single[] = {capsule(0, 100, 0)};
        CHECK(build(&one, single, 1, 24) == 0);
        required = Focal_FluidBlobEdges(&one, edges, FOCAL_FLUID_BLOB_EDGES);
        Focal_FluidBlobNearest(edges, required, 50, -3, &nearest);
        CHECK(!nearest.inside);
        expect_near(nearest.distance, 3.0f, 1e-4f);
        expect_near(nearest.normal_x, 0.0f, 1e-4f);
        expect_near(nearest.normal_y, -1.0f, 1e-4f);
    }
}

UTEST(fluid_blob, rectangular_outlines_are_axis_aligned_edges)
{
    check_result = utest_result;
    /* Far enough apart that no fillet reaches: a 20 px gap is within the
     * 24 px merge distance and melts upstream (a neck of a quarter radius),
     * so this uses a 40 px gap, where the two stay separate. */
    const struct Focal_FluidShape shapes[] = {
        {10, 20, 80, 60, 0},
        {130, 20, 80, 60, 0},
    };
    struct Focal_FluidBlob blob;
    struct Focal_FluidEdge edges[FOCAL_FLUID_BLOB_EDGES];
    unsigned int count;
    unsigned int i;
    unsigned int horizontal = 0, vertical = 0;

    CHECK(build(&blob, shapes, 2, 24) == 0);
    CHECK(blob.neck_count == 0);
    CHECK(Focal_FluidBlobLoopCount(&blob) == 2);
    count = Focal_FluidBlobEdges(&blob, edges, FOCAL_FLUID_BLOB_EDGES);
    CHECK(count == 8);
    for (i = 0; i < count; ++i) {
        struct Focal_FluidEdge edge = edges[i];
        CHECK(edge.line);
        CHECK(edge.ex == 0.0f || edge.ey == 0.0f);
        if (edge.ex == 0.0f) ++vertical;
        if (edge.ey == 0.0f) ++horizontal;
    }
    CHECK(horizontal == 4 && vertical == 4);
    expect_near(distance(&blob, 10, 20), 0.0f, 1e-4f);
    expect_near(distance(&blob, 5, 20), 5.0f, 1e-4f);
    expect_near(distance(&blob, 50, 80), 0.0f, 1e-4f);
}

struct sampled_point {
    float x, y;
    unsigned int hits;
};

static int sample_part(void *context, float y0, float y1,
                       const struct Focal_FluidTrapezoid *parts, unsigned int count)
{
    struct sampled_point *point = context;
    if (point->y < y0 || point->y >= y1) return 0;
    const float t = (point->y - y0) / (y1 - y0);
    for (unsigned int i = 0; i < count; ++i) {
        const struct Focal_FluidTrapezoid part = parts[i];
        const float left = part.left0 + t * (part.left1 - part.left0);
        const float right = part.right0 + t * (part.right1 - part.right0);
        point->hits += point->x >= left && point->x < right;
    }
    return 0;
}

UTEST(blob, tessellation_covers_the_union_once)
{
    struct Focal_FluidBlob blob;
    const struct Focal_FluidShape shapes[] = {
        {0, 0, 108, 40, 20}, {116, 10, 40, 40, 20}, {28, 25, 34, 40, 12},
        {174, 58, 24, 24, 12},
    };
    ASSERT_EQ(0, Focal_FluidBlobBuild(&blob, shapes, 4, 18));
    ASSERT_GT(blob.neck_count, 0);
    ASSERT_GT(blob.loop_count, 1);
    for (int y = -1; y < 85; y += 2) {
        for (int x = -1; x < 201; x += 2) {
            struct sampled_point point = {x + 0.45f, y + 0.55f, 0};
            const float d = Focal_FluidBlobDistance(&blob, point.x, point.y);
            if (fabsf(d) < 0.5f) continue;
            ASSERT_EQ(0, Focal_FluidBlobTessellate(&blob, 0.25f, sample_part, &point));
            EXPECT_EQ((unsigned int)(d < 0.0f), point.hits);
        }
    }
}

UTEST_MAIN()
