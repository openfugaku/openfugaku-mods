/* Circle and continuous corners, sampled 16x16 per texel in integers. */
#include "focal_corner_mask.h"

/* Count samples from the circle center along one subpixel row. Moving down
 * the quadrant only extends the covered interval, so each boundary advances
 * at most 16*radius times over the entire tile. */
static unsigned int disk_extent(unsigned int extent, unsigned int limit, int remaining)
{
    while (extent < limit) {
        int dx = (int)(extent * 2 + 1);
        if (dx * dx > remaining) break;
        ++extent;
    }
    return extent;
}

static void add_disk_row(int *changes, unsigned int radius, unsigned int extent, int sign)
{
    /* The interval ends at the circle center: full pixels to the right of
     * edge, plus at most one partial pixel on its left. Prefix-sum per row. */
    unsigned int edge = radius - extent / 16;
    int partial = (int)(extent % 16) * sign;
    changes[edge] += 16 * sign;
    if (partial) {
        changes[edge - 1] += partial;
        changes[edge] -= partial;
    }
}

static void store_row(unsigned char *row, const int *changes, unsigned int size)
{
    int covered = 0;
    for (unsigned int i = 0; i < size; ++i) {
        covered += changes[i];
        row[i] = (unsigned char)((covered * 255 + 128) / 256);
    }
}

void Focal_CornerMask_drawCircle(unsigned int radius, unsigned int width, unsigned char *pixels,
                                 unsigned int stride)
{
    unsigned int i, j, sy, outer_extent = 0, inner_extent = 0;
    int outer = (int)(radius * 32), inner = (int)((radius - width) * 32);
    /* Sample centers are odd integers in units of 1/32 pixel. For
     * radius <= 192, dx^2+dy^2 < 2^27 in these units, so the comparisons are
     * exact. Counting intervals gives every alpha byte, including subtracting
     * the inner disk for a border, in O(r^2+16r) work. */
    for (j = 0; j < radius; ++j) {
        int changes[FOCAL_CORNER_MASK_RADIUS + 1];
        for (i = 0; i <= radius; ++i) changes[i] = 0;
        for (sy = 0; sy < 16; ++sy) {
            int dy = (int)((radius - j) * 32 - sy * 2 - 1);
            int dy_squared = dy * dy;
            outer_extent = disk_extent(outer_extent, radius * 16, outer * outer - dy_squared);
            add_disk_row(changes, radius, outer_extent, 1);
            if (width) {
                inner_extent = disk_extent(inner_extent, (radius - width) * 16,
                                           inner * inner - dy_squared);
                add_disk_row(changes, radius, inner_extent, -1);
            }
        }
        store_row(pixels + j * stride, changes, radius);
    }
}

/* Three symmetric cubics, normalized to the full 1.52866-radius footprint
 * in units of 1/4096. Their shared control points give equal first and
 * second derivatives at both joins and zero curvature at the edges. The
 * remaining degrees of freedom fit the UIKit outline in shapes_check.c. */
struct corner_point { int x, y; };
static const struct corner_point continuous_controls[10] = {
    {4096, 0}, {2928, 0}, {2196, 0}, {1586, 244},
    {976, 488}, {488, 976}, {244, 1586},
    {0, 2196}, {0, 2928}, {0, 4096}
};

static int corner_lerp(int a, int b, int t)
{
    return (a * (16 - t) + b * t + 8) / 16;
}

static int corner_cubic(int a, int b, int c, int d, int t)
{
    int ab = corner_lerp(a, b, t), bc = corner_lerp(b, c, t);
    int cd = corner_lerp(c, d, t);
    return corner_lerp(corner_lerp(ab, bc, t), corner_lerp(bc, cd, t), t);
}

/* A monotone polyline permits a single forward walk over the sample rows. */
static void continuous_polyline(struct corner_point *points)
{
    unsigned int segment, step, n = 0;
    for (segment = 0; segment < 3; ++segment) {
        const struct corner_point *p = continuous_controls + segment * 3;
        for (step = 0; step < 16; ++step) {
            points[n].x = corner_cubic(p[0].x, p[1].x, p[2].x, p[3].x, (int)step);
            points[n].y = corner_cubic(p[0].y, p[1].y, p[2].y, p[3].y, (int)step);
            ++n;
        }
    }
    points[n] = continuous_controls[9];
}

/* Number of covered 1/16-pixel samples from the right edge, on a row.
 * The inset curve shares the outer curve's endpoints on the two inner edges. */
static unsigned int continuous_extent(const struct corner_point *points,
                                      unsigned int size, unsigned int inset,
                                      unsigned int row, unsigned int *segment)
{
    unsigned int span = size - inset, normalized, edge;
    int x, dy;
    if (!span || row < inset * 16u) return 0;
    normalized = ((row - inset * 16u) * 2u + 1u) * 128u / span;
    if (normalized >= 4096u) return span * 16u;
    while (*segment < 47u && points[*segment + 1].y < (int)normalized) ++*segment;
    dy = points[*segment + 1].y - points[*segment].y;
    x = points[*segment].x;
    if (dy) x += (points[*segment + 1].x - x) *
                 ((int)normalized - points[*segment].y) / dy;
    edge = inset * 16u + ((unsigned int)x * span * 16u + 2048u) / 4096u;
    return size * 16u - edge;
}

void Focal_CornerMask_drawContinuous(unsigned int size, unsigned int width, unsigned char *pixels,
                                     unsigned int stride)
{
    struct corner_point points[49];
    unsigned int i, j, sy, outer_segment = 0, inner_segment = 0;
    continuous_polyline(points);
    for (j = 0; j < size; ++j) {
        int changes[FOCAL_CORNER_MASK_RADIUS + 1];
        for (i = 0; i <= size; ++i) changes[i] = 0;
        for (sy = 0; sy < 16; ++sy) {
            unsigned int row = j * 16u + sy;
            add_disk_row(changes, size, continuous_extent(points, size, 0, row, &outer_segment), 1);
            if (width) add_disk_row(changes, size,
                continuous_extent(points, size, width, row, &inner_segment), -1);
        }
        store_row(pixels + j * stride, changes, size);
    }
}
