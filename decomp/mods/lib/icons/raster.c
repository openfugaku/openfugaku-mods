#include "include/x70_icon_raster.h"

#include <string.h>

#define ICON_SUPERSAMPLE 6u
/* (sx + 0.5) / ICON_SUPERSAMPLE: where sample sx sits in its pixel. */
static const double sample_offset[ICON_SUPERSAMPLE] = {
    0.5 / 6.0, 1.5 / 6.0, 2.5 / 6.0, 3.5 / 6.0, 4.5 / 6.0, 5.5 / 6.0};
_Static_assert(ICON_SUPERSAMPLE == 6u, "sample_offset lists six samples");
#define ICON_PI 3.14159265358979323846

/* The firmware mod link is freestanding and intentionally has no libm. */
static double absolute(double value) { return value < 0.0 ? -value : value; }
static double maximum(double a, double b) { return a > b ? a : b; }
static double square_root(double value)
{
    if (value <= 0.0) return 0.0;
    double estimate = value > 1.0 ? value : 1.0;
    for (unsigned int i = 0; i < 12; ++i) estimate = (estimate + value / estimate) * 0.5;
    return estimate;
}
static double sine(double value)
{
    while (value > ICON_PI) value -= 2.0 * ICON_PI;
    while (value < -ICON_PI) value += 2.0 * ICON_PI;
    double square = value * value;
    return value * (1.0 + square * (-1.0 / 6.0 + square * (1.0 / 120.0 +
        square * (-1.0 / 5040.0 + square / 362880.0))));
}
static double cosine(double value)
{
    while (value > ICON_PI) value -= 2.0 * ICON_PI;
    while (value < -ICON_PI) value += 2.0 * ICON_PI;
    double square = value * value;
    return 1.0 + square * (-1.0 / 2.0 + square * (1.0 / 24.0 +
        square * (-1.0 / 720.0 + square / 40320.0)));
}
static double arctangent_unit(double value)
{
    double magnitude = absolute(value);
    double estimate = magnitude * (ICON_PI / 4.0 + 0.273 * (1.0 - magnitude));
    return value < 0.0 ? -estimate : estimate;
}
static double arctangent2(double y, double x)
{
    double angle;
    if (absolute(x) >= absolute(y)) {
        angle = x < 0.0 ? ICON_PI : 0.0;
        if (x != 0.0) angle += arctangent_unit(y / x);
    } else {
        angle = y < 0.0 ? -ICON_PI / 2.0 : ICON_PI / 2.0;
        angle -= arctangent_unit(x / y);
    }
    if (angle > ICON_PI) angle -= 2.0 * ICON_PI;
    if (angle < -ICON_PI) angle += 2.0 * ICON_PI;
    return angle;
}

static int append_point(struct x70_icon_raster_path *out, double x, double y)
{
    struct x70_icon_raster_subpath *subpath;
    if (out->point_count >= X70_ICON_RASTER_POINTS || !out->subpath_count) return -1;
    subpath = &out->subpaths[out->subpath_count - 1u];
    if (subpath->count && out->points[out->point_count - 1u].x == x &&
        out->points[out->point_count - 1u].y == y) return 0;
    out->points[out->point_count++] = (struct x70_icon_raster_point){x, y};
    ++subpath->count;
    return 0;
}

static int begin_subpath(struct x70_icon_raster_path *out, double x, double y)
{
    if (out->subpath_count >= X70_ICON_RASTER_SUBPATHS ||
        out->point_count >= X70_ICON_RASTER_POINTS) return -1;
    out->subpaths[out->subpath_count++] = (struct x70_icon_raster_subpath){
        out->point_count, 0, 0};
    return append_point(out, x, y);
}

static int flatten_arc(struct x70_icon_raster_path *out,
                       struct x70_icon_raster_point start,
                       unsigned int segment, double rx, double ry,
                       double rotation, struct x70_icon_raster_point end)
{
    int large_arc = segment == 0x16 || segment == 0x18;
    int sweep = segment == 0x12 || segment == 0x16;
    while (rotation > 360.0) rotation -= 360.0;
    while (rotation < -360.0) rotation += 360.0;
    double phi = rotation * ICON_PI / 180.0;
    double cp = cosine(phi), sp = sine(phi);
    double half_x = (start.x - end.x) / 2.0;
    double half_y = (start.y - end.y) / 2.0;
    double prime_x = cp * half_x + sp * half_y;
    double prime_y = -sp * half_x + cp * half_y;
    double ratio, numerator, denominator, direction, coefficient;
    double center_prime_x, center_prime_y, center_x, center_y;
    double ux, uy, vx, vy, theta, delta, radius, steps_value;
    unsigned int steps;

    rx = absolute(rx); ry = absolute(ry);
    if (start.x == end.x && start.y == end.y) return 0;
    if (rx == 0.0 || ry == 0.0) return append_point(out, end.x, end.y);
    ratio = prime_x * prime_x / (rx * rx) + prime_y * prime_y / (ry * ry);
    if (ratio > 1.0) { double factor = square_root(ratio); rx *= factor; ry *= factor; }
    numerator = rx * rx * ry * ry - rx * rx * prime_y * prime_y -
        ry * ry * prime_x * prime_x;
    if (numerator < 0.0) numerator = 0.0;
    denominator = rx * rx * prime_y * prime_y + ry * ry * prime_x * prime_x;
    direction = large_arc == sweep ? -1.0 : 1.0;
    coefficient = denominator ? direction * square_root(numerator / denominator) : 0.0;
    center_prime_x = coefficient * rx * prime_y / ry;
    center_prime_y = coefficient * -ry * prime_x / rx;
    center_x = cp * center_prime_x - sp * center_prime_y +
        (start.x + end.x) / 2.0;
    center_y = sp * center_prime_x + cp * center_prime_y +
        (start.y + end.y) / 2.0;
    ux = (prime_x - center_prime_x) / rx;
    uy = (prime_y - center_prime_y) / ry;
    vx = (-prime_x - center_prime_x) / rx;
    vy = (-prime_y - center_prime_y) / ry;
    theta = arctangent2(uy, ux);
    delta = arctangent2(ux * vy - uy * vx, ux * vx + uy * vy);
    if (!sweep && delta > 0.0) delta -= 2.0 * ICON_PI;
    else if (sweep && delta < 0.0) delta += 2.0 * ICON_PI;
    radius = maximum(rx, ry);
    steps_value = absolute(delta) * square_root(radius * ICON_SUPERSAMPLE / 2.8);
    unsigned int rounded_steps = (unsigned int)steps_value;
    if ((double)rounded_steps < steps_value) ++rounded_steps;
    steps_value = rounded_steps;
    steps = steps_value < 4.0 ? 4u : (unsigned int)steps_value;
    if (steps > 96u) steps = 96u;
    for (unsigned int i = 1; i <= steps; ++i) {
        double angle = theta + delta * (double)i / (double)steps;
        double x = center_x + cp * rx * cosine(angle) - sp * ry * sine(angle);
        double y = center_y + sp * rx * cosine(angle) + cp * ry * sine(angle);
        if (i == steps) { x = end.x; y = end.y; }
        if (append_point(out, x, y)) return -1;
    }
    return 0;
}

static int flatten_path(const struct x70_icon_path_definition *path,
                        struct x70_icon_raster_path *out)
{
    unsigned int coordinate = 0;
    struct x70_icon_raster_point current = {0.0, 0.0}, start = {0.0, 0.0};
    for (unsigned int i = 0; i < path->segment_count; ++i) {
        unsigned int code = path->segments[i];
        double values[6] = {0};
        unsigned int count;
        switch (code) {
        case 0x00: count = 0; break;
        case 0x02: case 0x04: count = 2; break;
        case 0x06: case 0x08: count = 1; break;
        case 0x0a: count = 4; break;
        case 0x0c: count = 6; break;
        case 0x12: case 0x14: case 0x16: case 0x18: count = 5; break;
        default: return -1;
        }
        if (coordinate + count > path->coordinate_count) return -1;
        for (unsigned int j = 0; j < count; ++j)
            values[j] = (double)path->coordinates[coordinate++] / 16.0;
        if (code == 0x00) {
            if (!out->subpath_count) return -1;
            out->subpaths[out->subpath_count - 1u].closed = 1;
            current = start;
        } else if (code == 0x02) {
            current = start = (struct x70_icon_raster_point){values[0], values[1]};
            if (begin_subpath(out, current.x, current.y)) return -1;
        } else if (code == 0x04) {
            current = (struct x70_icon_raster_point){values[0], values[1]};
            if (append_point(out, current.x, current.y)) return -1;
        } else if (code == 0x06) {
            current.x = values[0];
            if (append_point(out, current.x, current.y)) return -1;
        } else if (code == 0x08) {
            current.y = values[0];
            if (append_point(out, current.x, current.y)) return -1;
        } else if (code == 0x0a) {
            struct x70_icon_raster_point origin = current;
            struct x70_icon_raster_point control = {values[0], values[1]};
            struct x70_icon_raster_point end = {values[2], values[3]};
            for (unsigned int step = 1; step <= 16; ++step) {
                double t = (double)step / 16.0, inverse = 1.0 - t;
                double x = inverse * inverse * origin.x + 2.0 * inverse * t * control.x + t * t * end.x;
                double y = inverse * inverse * origin.y + 2.0 * inverse * t * control.y + t * t * end.y;
                if (append_point(out, x, y)) return -1;
            }
            current = end;
        } else if (code == 0x0c) {
            struct x70_icon_raster_point origin = current;
            struct x70_icon_raster_point first = {values[0], values[1]};
            struct x70_icon_raster_point second = {values[2], values[3]};
            struct x70_icon_raster_point end = {values[4], values[5]};
            for (unsigned int step = 1; step <= 16; ++step) {
                double t = (double)step / 16.0, inverse = 1.0 - t;
                double x = inverse * inverse * inverse * origin.x +
                    3.0 * inverse * inverse * t * first.x +
                    3.0 * inverse * t * t * second.x + t * t * t * end.x;
                double y = inverse * inverse * inverse * origin.y +
                    3.0 * inverse * inverse * t * first.y +
                    3.0 * inverse * t * t * second.y + t * t * t * end.y;
                if (append_point(out, x, y)) return -1;
            }
            current = end;
        } else {
            struct x70_icon_raster_point end = {values[3], values[4]};
            if (!out->subpath_count || flatten_arc(out, current, code,
                values[0], values[1], values[2], end)) return -1;
            current = end;
        }
    }
    return coordinate == path->coordinate_count ? 0 : -1;
}

static double segment_distance(struct x70_icon_raster_point point,
                               struct x70_icon_raster_point a,
                               struct x70_icon_raster_point b, int extend_start,
                               int extend_end, double radius)
{
    double dx = b.x - a.x, dy = b.y - a.y;
    double length2 = dx * dx + dy * dy;
    double t = length2 ? ((point.x - a.x) * dx + (point.y - a.y) * dy) / length2 : 0.0;
    /* Only square caps extend a segment: the root (soft-float divides) is skipped otherwise. */
    double extra = length2 && (extend_start || extend_end) ? radius / square_root(length2) : 0.0;
    double low = extend_start ? -extra : 0.0;
    double high = extend_end ? 1.0 + extra : 1.0;
    if (t < low) t = low;
    if (t > high) t = high;
    dx = point.x - (a.x + t * (b.x - a.x));
    dy = point.y - (a.y + t * (b.y - a.y));
    return dx * dx + dy * dy;
}

/* One segment of a stroked path on one scanline. */
struct stroke_segment {
    struct x70_icon_raster_point a, b;
    double y, radius;
    unsigned int width;           /* the cell's pixels across */
    int round_start, round_end, square_start, square_end;
};

/* Whether the stroke of `segment` covers the scanline's sample `n`, ICON_SUPERSAMPLE of them a pixel. */
static int stroke_contains(const struct stroke_segment *segment, unsigned int n)
{
    const struct x70_icon_raster_point a = segment->a, b = segment->b;
    const double x = ((double)(n / ICON_SUPERSAMPLE) + sample_offset[n % ICON_SUPERSAMPLE]) * 24.0 / segment->width;
    const double y = segment->y, radius2 = segment->radius * segment->radius;
    if (segment_distance((struct x70_icon_raster_point){x, y}, a, b, segment->square_start, segment->square_end,
                         segment->radius) <= radius2) return 1;
    return (segment->round_start && (x - a.x) * (x - a.x) + (y - a.y) * (y - a.y) <= radius2) ||
        (segment->round_end && (x - b.x) * (x - b.x) + (y - b.y) * (y - b.y) <= radius2);
}

/* The samples [*first, *end) the stroke of `segment` covers, none when 0. A stroked segment is convex, so
 * they are one run: from the sample next to where the segment comes nearest to the scanline, its ends are
 * found by halving, about 15 distance tests for a run of any length. Soft-float doubles make each
 * expensive: testing every sample took 150 million instructions for one 25-pixel check mark. */
static int stroke_run(const struct stroke_segment *segment, unsigned int *first, unsigned int *end)
{
    const struct x70_icon_raster_point a = segment->a, b = segment->b;
    const unsigned int samples = segment->width * ICON_SUPERSAMPLE;
    const double y = segment->y;
    double x = a.x, near;
    unsigned int inside, outside, tries;
    if ((a.y < y && b.y > y) || (b.y < y && a.y > y)) x += (y - a.y) * (b.x - a.x) / (b.y - a.y);
    else if (absolute(b.y - y) < absolute(a.y - y)) x = b.x;
    near = x * segment->width * ICON_SUPERSAMPLE / 24.0 - 1.5;
    inside = near <= 0.0 ? 0u : near >= (double)samples ? samples - 1u : (unsigned int)near;
    for (tries = 0; inside < samples && !stroke_contains(segment, inside); ++inside)
        if (++tries == 4u) return 0;
    if (inside >= samples) return 0;
    *first = inside;
    for (outside = 0; outside < *first;) {
        const unsigned int middle = outside + (*first - outside) / 2u;
        if (stroke_contains(segment, middle)) *first = middle;
        else outside = middle + 1u;
    }
    *end = inside + 1u;
    for (outside = samples; *end < outside;) {
        const unsigned int middle = *end + (outside - *end) / 2u;
        if (stroke_contains(segment, middle)) *end = middle + 1u;
        else outside = middle;
    }
    return 1;
}

static unsigned int mask_coverage(unsigned char mask)
{
    unsigned int count = 0;
    for (unsigned int bit = 0; bit < ICON_SUPERSAMPLE; ++bit)
        count += (mask >> bit) & 1u;
    return count;
}

static void scanline_fill(struct x70_icon_raster *raster,
                          const struct x70_icon_raster_path *path,
                          unsigned int rule, unsigned int width, double y)
{
    unsigned int crossing_count = 0;
    for (unsigned int p = 0; p < path->subpath_count; ++p) {
        const struct x70_icon_raster_subpath *sub = &path->subpaths[p];
        if (sub->count < 3u) continue;
        for (unsigned int i = 0; i < sub->count; ++i) {
            struct x70_icon_raster_point a = path->points[sub->first + i];
            struct x70_icon_raster_point b = path->points[sub->first + ((i + 1u) % sub->count)];
            if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
                if (crossing_count >= X70_ICON_RASTER_POINTS) return;
                raster->crossings[crossing_count++] = (struct x70_icon_raster_crossing){
                    (float)(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y)),
                    b.y > a.y ? 1 : -1};
            }
        }
    }
    for (unsigned int i = 1; i < crossing_count; ++i) {
        struct x70_icon_raster_crossing value = raster->crossings[i];
        unsigned int j = i;
        while (j && raster->crossings[j - 1u].x > value.x) {
            raster->crossings[j] = raster->crossings[j - 1u];
            --j;
        }
        raster->crossings[j] = value;
    }
    int winding = 0, inside = 0;
    double begin = 0.0;
    for (unsigned int i = 0; i < crossing_count; ++i) {
        int before = rule == 0x1900u ? inside : winding != 0;
        if (rule == 0x1900u) inside ^= 1;
        else winding += raster->crossings[i].winding;
        int after = rule == 0x1900u ? inside : winding != 0;
        double crossing = raster->crossings[i].x;
        if (!before && after) begin = crossing;
        else if (before && !after) {
            double end = crossing;
            double left = begin * (double)width / 24.0;
            double right = end * (double)width / 24.0;
            /* Only the pixels the span can touch, and no divide per sample: a soft-float divide
             * for every sample of every pixel froze the X-T3 for minutes drawing the keyboard. */
            unsigned int x = left > 1.0 ? (unsigned int)left - 1u : 0u;
            unsigned int stop = right <= 0.0 ? 0u : right + 2.0 < (double)width ? (unsigned int)right + 2u : width;
            for (; x < stop; ++x) {
                for (unsigned int sx = 0; sx < ICON_SUPERSAMPLE; ++sx) {
                    double sample = (double)x + sample_offset[sx];
                    if (sample > left && sample < right)
                        raster->mask[x + 1u] |= (unsigned char)(1u << sx);
                }
            }
        }
    }
}

static void scanline_stroke(struct x70_icon_raster *raster,
                            const struct x70_icon_path_definition *definition,
                            const struct x70_icon_raster_path *path,
                            unsigned int width, double y, unsigned int outline)
{
    if (!path->point_count) return;
    double source_width = ((double)definition->stroke_width + 2.0 * outline) / 16.0;
    double radius = source_width * 0.5;
    const unsigned int cap = definition->stroke_cap;
    for (unsigned int p = 0; p < path->subpath_count; ++p) {
        const struct x70_icon_raster_subpath *sub = &path->subpaths[p];
        const unsigned int segments = sub->closed ? sub->count : sub->count - 1u;
        if (sub->count < 2) continue;
        for (unsigned int i = 0; i < segments; ++i) {
            const struct stroke_segment segment = {
                .a = path->points[sub->first + i], .b = path->points[sub->first + ((i + 1u) % sub->count)],
                .y = y, .radius = radius, .width = width,
                .round_start = cap == 0x1701 && !sub->closed && i == 0,
                .round_end = cap == 0x1701 && !sub->closed && i + 1u == segments,
                .square_start = cap == 0x1702 && !sub->closed && i == 0,
                .square_end = cap == 0x1702 && !sub->closed && i + 1u == segments,
            };
            const double low = segment.a.y < segment.b.y ? segment.a.y : segment.b.y;
            const double high = segment.a.y < segment.b.y ? segment.b.y : segment.a.y;
            unsigned int n, end;
            /* Only a segment with a point within `radius` of the scanline can touch it. */
            if (y < low - radius || y > high + radius || !stroke_run(&segment, &n, &end)) continue;
            for (; n < end; ++n)
                raster->mask[n / ICON_SUPERSAMPLE + 1u] |= (unsigned char)(1u << n % ICON_SUPERSAMPLE);
        }
    }
}

int x70_icon_rasterize(struct x70_icon_raster *raster,
                       const struct x70_icon_definition *icon,
                       unsigned int width, unsigned int height,
                       unsigned int outline, unsigned char *pixels)
{
    unsigned int cached;
    if (!raster || !icon || !pixels || !width || !height || !icon->path_count ||
        width > X70_ICON_RASTER_MAX_SIZE || height > X70_ICON_RASTER_MAX_SIZE)
        return -1;
    cached = icon->path_count <= X70_ICON_RASTER_PATHS ? icon->path_count : 0u;
    for (unsigned int p = 0; p < icon->path_count; ++p) {
        struct x70_icon_raster_path *slot = &raster->paths[cached ? p : 0u];
        slot->point_count = slot->subpath_count = 0;
        if (flatten_path(&icon->paths[p], slot)) return -1;
    }
    unsigned int cell_width = width + 2u;
    unsigned int cell_height = height + 2u;
    memset(pixels, 0, cell_width * cell_height);
    for (unsigned int y = 0; y < cell_height; ++y) {
        if (!y || y + 1u == cell_height) continue;
        memset(raster->coverage, 0, cell_width);
        for (unsigned int sy = 0; sy < ICON_SUPERSAMPLE; ++sy) {
            double py = ((double)y - 1.0 + ((double)sy + 0.5) / ICON_SUPERSAMPLE) *
                24.0 / height;
            memset(raster->mask, 0, cell_width);
            for (unsigned int p = 0; p < icon->path_count; ++p) {
                const struct x70_icon_path_definition *definition = &icon->paths[p];
                struct x70_icon_raster_path *points = &raster->paths[cached ? p : 0u];
                if (!cached) {
                    points->point_count = points->subpath_count = 0;
                    if (flatten_path(definition, points)) return -1;
                }
                if (definition->paint_modes & 2u)
                    scanline_fill(raster, points, definition->fill_rule, width, py);
                if (definition->paint_modes & 1u)
                    scanline_stroke(raster, definition, points, width, py, outline);
            }
            for (unsigned int x = 1; x + 1u < cell_width; ++x)
                raster->coverage[x] = (unsigned char)(raster->coverage[x] +
                    mask_coverage(raster->mask[x]));
        }
        for (unsigned int x = 1; x + 1u < cell_width; ++x) {
            pixels[y * cell_width + x] = (unsigned char)((raster->coverage[x] * 255u +
                (ICON_SUPERSAMPLE * ICON_SUPERSAMPLE) / 2u) /
                (ICON_SUPERSAMPLE * ICON_SUPERSAMPLE));
        }
    }
    return 0;
}
