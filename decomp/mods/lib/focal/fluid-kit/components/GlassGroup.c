#include "focal_effects_layout.h"
/* The Focal component for Fluid Kit's Glass.Group (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov). Core builds the outline from placed panes. */
#include "../fluid_kit_internal.h"
#include "Blob.h"
#include "GlassInternal.h"
#include "focal_content.h"
#include "focal_gesture.h"
#ifdef FOCAL_PREVIEW_COLOR_SCHEME
#include "focal_preview.h"
#endif

#include "../core/FluidMath.h"
#include "../core/GlassVolume.h"
#include <string.h>

/* The group owns its fill, and the children own content and gestures. The
 * silhouette is published as ordinary display-list rectangles, with the
 * rest of the layer tree. Layout may change again while VGLIB draws it. */
#define GLASS_GROUP_NESTING 8u

struct glass_paint {
    struct Focal_FluidGlassLook look;
    Clay_Color top_rim, bottom_rim;
};

struct glass_pane {
    uint32_t id;
    float radius;
    struct glass_paint paint;
};

struct glass_surface {
    const struct Focal_FluidShape *shapes;
    const struct glass_paint *paint;
    unsigned int count;
    float merge;
};

struct glass_group {
    uint32_t id, surface, outline;
    float merge, quality;
    struct glass_paint paint;
    unsigned int depth, pane_count, shape_count;
    struct glass_pane panes[FOCAL_FLUID_BLOB_SHAPES];
    struct Focal_FluidShape shapes[FOCAL_FLUID_BLOB_SHAPES];
    struct glass_paint paints[FOCAL_FLUID_BLOB_SHAPES];
};

static struct glass_group *glass_group_stack[GLASS_GROUP_NESTING];
static unsigned int glass_group_depth;

static struct glass_group *glass_groupTop(void)
{
    return glass_group_depth && glass_group_depth <= GLASS_GROUP_NESTING
        ? glass_group_stack[glass_group_depth - 1] : 0;
}

static struct glass_paint glass_paint(const struct Focal_FluidGlassLook *look)
{
    return (struct glass_paint){
        *look,
        Focal_Fluid_withAlpha(look->shine_color, look->rim_top * look->depth_scale),
        Focal_Fluid_withAlpha(look->shine_color, look->rim_bottom * look->depth_scale),
    };
}

struct glass_interval { int left, right; };

/* The runs in a row are disjoint. Identical runs on following rows can
 * share one quad, including the straight sides of a tall moving pane. */
struct glass_strip {
    int left, right, top, bottom;
    Clay_Color from, to;
};

enum { GLASS_ACTIVE_STRIPS = 32 };

struct glass_scan {
    struct Focal_LayerPainter *painter;
    unsigned int strip_count;
    struct glass_paint paint;
    Clay_Color outline;
    const struct Focal_FluidGlassVolume *volume;
    unsigned int count, gradients, splits, previous_count, above_count, hairline_count;
    unsigned int gradient_limit, split_limit;
    float quality;
    int previous_y;
    int z;
    int outline_only;
    int hairline;
    union {
        struct {
            struct glass_interval previous[FOCAL_FLUID_BLOB_EDGES];
            struct glass_interval above[FOCAL_FLUID_BLOB_EDGES];
        };
        struct glass_strip strips[GLASS_ACTIVE_STRIPS];
    };
};

static int glass_matches(Clay_Color a, Clay_Color b);

static void glass_flushStrip(struct glass_scan *scan, unsigned int i)
{
    const struct glass_strip *s = &scan->strips[i];
    Focal_LayerPainter_fill(scan->painter,
        (Clay_BoundingBox){s->left, s->top, s->right - s->left, s->bottom - s->top},
        s->from, s->to, 1);
    scan->strips[i] = scan->strips[--scan->strip_count];
}

static void glass_strip(struct glass_scan *scan, int left, int right, int y,
                        Clay_Color from, Clay_Color to)
{
    for (unsigned int i = 0; i < scan->strip_count;) {
        struct glass_strip *s = &scan->strips[i];
        if (s->bottom < y) {
            glass_flushStrip(scan, i);
            continue;
        }
        if (s->bottom == y && left == s->left && right == s->right &&
            glass_matches(s->from, from) && glass_matches(s->to, to)) {
            ++s->bottom;
            return;
        }
        ++i;
    }
    if (scan->strip_count == GLASS_ACTIVE_STRIPS) glass_flushStrip(scan, 0);
    scan->strips[scan->strip_count++] = (struct glass_strip){left, right, y, y + 1, from, to};
}

static void glass_span(struct glass_scan *scan, Clay_Color color,
                       int left, int right, int top, int bottom, int z,
                       const struct Focal_LayerGradient *gradient)
{
    if (right <= left || bottom <= top || color.a <= 0) return;
    if (scan->painter) {
        const Clay_Color from = gradient ? gradient->from : color;
        const Clay_Color to = gradient ? gradient->to : color;
        if (bottom == top + 1) glass_strip(scan, left, right, top, from, to);
        else Focal_LayerPainter_fill(scan->painter,
            (Clay_BoundingBox){left, top, right - left, bottom - top}, from, to,
            gradient && gradient->across);
        return;
    }
    CLAY(FOCAL_IDI("glass span", scan->count++), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(right - left), CLAY_SIZING_FIXED(bottom - top)}},
        .backgroundColor = gradient ? (Clay_Color){0} : color,
        .custom = {.customData = Focal_LayerLayout_gradient(gradient)},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {left, top}, .zIndex = z},
    }) {}
}

/* Volume replaces the solid fill command. These budgets count only extra
 * subdivisions and gradients, keeping the exact silhouette and its rim even
 * when a large group uses up its shading detail. */
enum {
    GLASS_VOLUME_GRADIENTS = 192,
    GLASS_VOLUME_SPLITS = 96,
    GLASS_GROUP_HAIRLINE_SPANS = 128,
};
static struct Focal_LayerGradient volume_gradients[GLASS_VOLUME_GRADIENTS];

static float color_delta(Clay_Color a, Clay_Color b)
{
    const float rg = fluid_max(fluid_abs(a.r - b.r), fluid_abs(a.g - b.g));
    return fluid_max(rg, fluid_max(fluid_abs(a.b - b.b), fluid_abs(a.a - b.a)));
}

static void glass_volumeSpan(struct glass_scan *scan, int left, int right,
                             int top, int bottom, unsigned int depth)
{
    const int width = right - left, height = bottom - top;
    if (width <= 0 || height <= 0) return;
    if (!scan->volume->reach) {
        glass_span(scan, scan->paint.look.fill, left, right, top, bottom, scan->z, NULL);
        return;
    }
    const float x = left + width * 0.5f, y = top + height * 0.5f;
    const Clay_Color middle = Focal_FluidGlassVolume_color(scan->volume, x, y);
    if (scan->splits >= scan->split_limit && scan->gradients >= scan->gradient_limit) {
        glass_span(scan, middle, left, right, top, bottom, scan->z, NULL);
        return;
    }
    const Clay_Color west = width == 1 ? middle :
        Focal_FluidGlassVolume_color(scan->volume, left, y);
    const Clay_Color east = width == 1 ? middle :
        Focal_FluidGlassVolume_color(scan->volume, right, y);
    const Clay_Color north = height == 1 ? middle :
        Focal_FluidGlassVolume_color(scan->volume, x, top);
    const Clay_Color south = height == 1 ? middle :
        Focal_FluidGlassVolume_color(scan->volume, x, bottom);

    const float change_x = fluid_max(color_delta(west, middle), color_delta(east, middle));
    const float change_y = fluid_max(color_delta(north, middle), color_delta(south, middle));
    const int across = change_x >= change_y;
    const float change = across ? change_x : change_y;
    const Clay_Color from = across ? west : north, to = across ? east : south;
    const float error = color_delta(middle, Focal_Fluid_mix(from, to, 0.5f));
    /* When color varies in both directions, split across the direction the
     * gradient cannot represent. Adjacent spans sample their shared edge. */
    const int cross = change_x > 3 && change_y > 3 && (across ? height : width) >= 4;
    const int split_across = cross ? !across : across;
    const int length = split_across ? width : height;
    /* Split a steep falloff only where a linear span would flatten it. Favor
     * a cut inside the shaded edge when the rest is a long, flat interior. */
    if ((cross || (error > 3 && length >= 6)) &&
        depth < 3 && scan->splits < scan->split_limit) {
        const int reach = (int)scan->volume->reach;
        int cut = length / 2;
        if (!cross && reach >= 3 && length > 2 * reach)
            cut = color_delta(from, middle) >= color_delta(to, middle) ? reach : length - reach;
        ++scan->splits;
        if (split_across) {
            glass_volumeSpan(scan, left, left + cut, top, bottom, depth + 1);
            glass_volumeSpan(scan, left + cut, right, top, bottom, depth + 1);
        } else {
            glass_volumeSpan(scan, left, right, top, top + cut, depth + 1);
            glass_volumeSpan(scan, left, right, top + cut, bottom, depth + 1);
        }
        return;
    }
    const struct Focal_LayerGradient *gradient = NULL;
    if (change >= 1 && error <= 3 && scan->gradients < scan->gradient_limit) {
        struct Focal_LayerGradient *stops = &volume_gradients[scan->gradients++];
        *stops = (struct Focal_LayerGradient){from, to, across};
        gradient = stops;
    }
    glass_span(scan, middle, left, right, top, bottom, scan->z, gradient);
}

static struct glass_interval glass_pixels(const struct Focal_FluidTrapezoid *part, float t)
{
    return (struct glass_interval){
        (int)fluid_ceil(part->left0 + t * (part->left1 - part->left0) - 0.5f),
        (int)fluid_ceil(part->right0 + t * (part->right1 - part->right0) - 0.5f),
    };
}

static void glass_fillBand(struct glass_scan *scan, float y0, float y1,
                           const struct Focal_FluidTrapezoid *part, int start, int end)
{
    struct glass_interval run = {0};
    int top = start;
    if (part->left0 == part->left1 && part->right0 == part->right1) {
        run = glass_pixels(part, 0);
    } else {
        for (int y = start; y < end; ++y) {
            const struct glass_interval row = glass_pixels(part, (y + 0.5f - y0) / (y1 - y0));
            if (row.left == run.left && row.right == run.right) continue;
            glass_volumeSpan(scan, run.left, run.right, top, y, 0);
            top = y;
            run = row;
        }
    }
    glass_volumeSpan(scan, run.left, run.right, top, end, 0);
}

/* A merged group paints one shared material. Upstream then lays a tinted
 * child's fill over that surface; separate panes already paint their own
 * fill, so this pass is used only after a merged contour succeeds. */
static int glass_tintTrapezoids(void *context, float y0, float y1,
                                const struct Focal_FluidTrapezoid *parts,
                                unsigned int count)
{
    struct glass_scan *scan = context;
    const int start = (int)fluid_floor(y0), end = (int)fluid_ceil(y1);
    for (unsigned int i = 0; i < count; ++i)
        glass_fillBand(scan, y0, y1, &parts[i], start, end);
    return 0;
}

static void glass_groupTints(const struct glass_group *group, struct glass_scan *scan,
                             struct Focal_FluidBlob *blob)
{
    struct Focal_FluidGlassVolume solid = {0};
    scan->volume = &solid;
    scan->hairline = scan->outline_only = 0;
    for (unsigned int i = 0; i < group->shape_count; ++i) {
        const struct glass_paint *paint = &group->paints[i];
        if (paint->look.fill.a <= 0 || color_delta(paint->look.fill, group->paint.look.fill) <= 1)
            continue;
        if (Focal_FluidBlobBuild(blob, &group->shapes[i], 1, 0) != 0) continue;
        scan->paint = *paint;
        scan->z = (int)i * 4 + 4;
        Focal_FluidBlobTessellate(blob, 0.25f, glass_tintTrapezoids, scan);
    }
}

/* A rim is the part of a row outside the neighboring row: the contour
 * subtracted from a copy shifted by one pixel, clipped to the fill. */
static void glass_rim(struct glass_scan *scan, Clay_Color color, int y,
                      const struct glass_interval *row, unsigned int count,
                      const struct glass_interval *other, unsigned int other_count)
{
    unsigned int next = 0;
    if (color.a <= 0) return;
    for (unsigned int i = 0; i < count; ++i) {
        int at = row[i].left;
        const int end = row[i].right;
        while (next < other_count && other[next].right <= at) ++next;
        for (unsigned int j = next; j < other_count && other[j].left < end; ++j) {
            const int left = other[j].left;
            if (left > at) glass_span(scan, color, at, left, y, y + 1, scan->z + 2, NULL);
            if (other[j].right > at) at = other[j].right;
            if (at >= end) break;
        }
        glass_span(scan, color, at, end, y, y + 1, scan->z + 2, NULL);
    }
}

static void glass_outlineSpan(struct glass_scan *scan, Clay_Color color,
                              int left, int right, int top, int bottom)
{
    if (color.a <= 0 || right <= left || bottom <= top) return;
    if (scan->hairline && scan->hairline_count >= GLASS_GROUP_HAIRLINE_SPANS) return;
    if (scan->hairline) ++scan->hairline_count;
    glass_span(scan, color, left, right, top, bottom, scan->z + 3, NULL);
}

/* A one-pixel inset stroke is the row minus the pixels which have fill on
 * all four sides. Intersect the three scan lines so corners paint once. */
static void glass_outlineRow(struct glass_scan *scan, const struct glass_interval *below,
                             unsigned int below_count)
{
    unsigned int a = 0, b = 0;
    const int y = scan->previous_y;
    for (unsigned int i = 0; i < scan->previous_count; ++i) {
        const struct glass_interval span = scan->previous[i];
        int outside = span.left;
        while (a < scan->above_count && b < below_count) {
            const struct glass_interval upper = scan->above[a], lower = below[b];
            const int lo = (int)fluid_max(span.left + 1, fluid_max(upper.left, lower.left));
            const int hi = (int)fluid_min(span.right - 1, fluid_min(upper.right, lower.right));
            if (lo < hi) {
                glass_outlineSpan(scan, scan->outline, outside, lo, y, y + 1);
                outside = hi;
            }
            const int end = upper.right < lower.right ? upper.right : lower.right;
            if (end >= span.right - 1) break;
            a += upper.right == end;
            b += lower.right == end;
        }
        glass_outlineSpan(scan, scan->outline, outside, span.right, y, y + 1);
    }
}

static void glass_rimRow(struct glass_scan *scan, int y,
                         const struct glass_interval *row, unsigned int count)
{
    if (scan->previous_count) {
        const unsigned int overlaps = y == scan->previous_y + 1 ? count : 0;
        if (scan->outline_only || scan->hairline) {
            glass_outlineRow(scan, row, overlaps);
            scan->above_count = overlaps ? scan->previous_count : 0;
            if (scan->above_count)
                memcpy(scan->above, scan->previous, scan->above_count * sizeof(*row));
        }
        if (!scan->outline_only) {
            glass_rim(scan, scan->paint.bottom_rim, scan->previous_y,
                      scan->previous, scan->previous_count, row, overlaps);
        }
        if (!overlaps) scan->previous_count = 0;
    }
    if (!scan->outline_only) {
        glass_rim(scan, scan->paint.top_rim, y, row, count, scan->previous, scan->previous_count);
    }
    if (count) memcpy(scan->previous, row, count * sizeof(*row));
    scan->previous_count = count;
    scan->previous_y = y;
}

static int glass_trapezoids(void *context, float y0, float y1,
                            const struct Focal_FluidTrapezoid *parts, unsigned int count)
{
    struct glass_scan *scan = context;
    const int start = (int)fluid_ceil(y0 - 0.5f), end = (int)fluid_ceil(y1 - 0.5f);
    struct glass_interval row[FOCAL_FLUID_BLOB_EDGES];
    int straight = 1;
    if (start == end) return 0;
    for (unsigned int i = 0; i < count; ++i) {
        if (!scan->outline_only) glass_fillBand(scan, y0, y1, &parts[i], start, end);
        straight &= parts[i].left0 == parts[i].left1 && parts[i].right0 == parts[i].right1;
    }
    if (!scan->outline_only && !scan->hairline &&
        scan->paint.top_rim.a <= 0 && scan->paint.bottom_rim.a <= 0) return 0;

    const int stop = straight && end - start > 1 ?
        start + (scan->outline_only || scan->hairline ? 2 : 1) : end;
    for (int y = start; y < stop; ++y) {
        const float t = (y + 0.5f - y0) / (y1 - y0);
        unsigned int used = 0;
        for (unsigned int i = 0; i < count; ++i) {
            const struct glass_interval span = glass_pixels(&parts[i], t);
            if (span.right > span.left) row[used++] = span;
        }
        glass_rimRow(scan, y, row, used);
    }
    if (straight && (scan->outline_only || scan->hairline) && end - start > 2) {
        /* Every interior row in a straight band shares the same side edges. */
        for (unsigned int i = 0; i < scan->previous_count; ++i) {
            const struct glass_interval part = scan->previous[i];
            glass_outlineSpan(scan, scan->outline, part.left, part.left + 1,
                              start + 1, end - 1);
            if (part.right > part.left + 1)
                glass_outlineSpan(scan, scan->outline, part.right - 1, part.right,
                                  start + 1, end - 1);
        }
    }
    scan->previous_y = end - 1;
    return 0;
}

static void glass_backdropMarker(const struct Focal_FluidBlob *blob, unsigned int index,
                                 int z, void *data)
{
    const float x = fluid_floor(blob->x), y = fluid_floor(blob->y);
    CLAY(FOCAL_IDI("glass backdrop", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(fluid_ceil(blob->x + blob->width) - x),
                             CLAY_SIZING_FIXED(fluid_ceil(blob->y + blob->height) - y)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}, .zIndex = z},
        .custom = {.customData = data},
    }) {}
}

/* Fit nearby coverage samples to a linear span in premultiplied color.
 * GLES interpolates the supplied straight colors; test that interpolation
 * at pixel centers after clamping its extrapolated vertex colors. */
static Clay_Color glass_stops(Clay_Color a, Clay_Color b, float t)
{
    return (Clay_Color){
        fluid_min(255, fluid_max(0, a.r + t * (b.r - a.r))),
        fluid_min(255, fluid_max(0, a.g + t * (b.g - a.g))),
        fluid_min(255, fluid_max(0, a.b + t * (b.b - a.b))),
        fluid_min(255, fluid_max(0, a.a + t * (b.a - a.a))),
    };
}

static int glass_matches(Clay_Color a, Clay_Color b)
{
    const float alpha = fluid_min(a.a, b.a) / 255;
    return fluid_abs(a.a - b.a) <= 3 && alpha * fluid_abs(a.r - b.r) <= 3 &&
        alpha * fluid_abs(a.g - b.g) <= 3 && alpha * fluid_abs(a.b - b.b) <= 3;
}

enum { GLASS_EDGE_SAMPLES = 16 };

static void glass_edgeRuns(struct glass_scan *scan, int x, int y, const Clay_Color *c, int count)
{
    while (count) {
        int n = count;
        Clay_Color from = c[0], to = c[0];
        for (; n > 1; --n) {
            const float half = 0.5f / (n - 1);
            from = glass_stops(c[0], c[n - 1], -half);
            to = glass_stops(c[0], c[n - 1], 1 + half);
            int i = 0;
            for (; i < n && glass_matches(c[i], glass_stops(from, to, (i + 0.5f) / n)); ++i) {}
            if (i == n) break;
        }
        if (n == 1) from = to = c[0];
        if (from.a >= 0.5f || to.a >= 0.5f)
            glass_strip(scan, x, x + n, y, from, to);
        x += n;
        c += n;
        count -= n;
    }
}

/* Distance is a lower bound on the number of pixels until the next edge.
 * Only the narrow rim needs individual samples. Keep contiguous interiors
 * in the same volume shading path as other quality levels. */
static void glass_coveredContour(struct glass_scan *scan, const struct Focal_FluidBlob *blob)
{
    const float band = scan->paint.look.hair + 0.75f;
    const int left = (int)fluid_floor(blob->x - band);
    const int right = (int)fluid_ceil(blob->x + blob->width + band);
    const int top = (int)fluid_floor(blob->y - band);
    const int bottom = (int)fluid_ceil(blob->y + blob->height + band);
    /* Extrude equal interior intervals before sampling the volume. This lets
     * long straight sides use a vertical gradient over their full height. */
    struct interior { int left, right, top, bottom; } interiors[2 * FOCAL_FLUID_BLOB_SHAPES];
    unsigned int count = 0;
    for (int y = top; y < bottom; ++y) {
        int start = left, previous = -1;
        Clay_Color samples[GLASS_EDGE_SAMPLES];
        int sample_count = 0;
        for (int x = left; x <= right;) {
            struct Focal_FluidNearest edge;
            int kind = -1, step = 1;
            Clay_Color next = {0};
            if (x < right) {
                Focal_FluidGlassVolume_nearest(scan->volume, x + 0.5f, y + 0.5f, &edge);
                if (edge.distance > band) {
                    kind = edge.inside ? 1 : 0;
                    step = (int)fluid_max(1, fluid_floor(edge.distance - band));
                } else {
                    kind = 2;
                    next = Focal_FluidGlassVolume_edgeColor(scan->volume, &edge, x + 0.5f, y + 0.5f);
                }
            }
            if (kind != previous || sample_count == GLASS_EDGE_SAMPLES) {
                if (previous == 1) {
                    unsigned int i = 0;
                    while (i < count && (interiors[i].left != start || interiors[i].right != x ||
                                         interiors[i].bottom != y)) ++i;
                    if (i < count) {
                        ++interiors[i].bottom;
                    } else if (count < 2 * FOCAL_FLUID_BLOB_SHAPES) {
                        interiors[count++] = (struct interior){start, x, y, y + 1};
                    } else {
                        glass_volumeSpan(scan, start, x, y, y + 1, 0);
                    }
                }
                if (sample_count) glass_edgeRuns(scan, start, y, samples, sample_count);
                sample_count = 0;
                start = x;
                previous = kind;
            }
            if (kind == 2) samples[sample_count++] = next;
            if (x == right) break;
            x += step > right - x ? right - x : step;
        }
        for (unsigned int i = 0; i < count;) {
            if (interiors[i].bottom == y + 1 && y + 1 < bottom) { ++i; continue; }
            glass_volumeSpan(scan, interiors[i].left, interiors[i].right,
                             interiors[i].top, interiors[i].bottom, 0);
            interiors[i] = interiors[--count];
        }
    }
}

static void glass_drawContour(struct glass_scan *scan, struct Focal_FluidGlassVolume *volume,
                              const struct Focal_FluidBlob *blob, unsigned int index)
{
    const struct Focal_FluidGlassLook *look = &scan->paint.look;
    const unsigned int before = scan->count;
    if (scan->outline_only || scan->hairline)
        scan->outline = Focal_Fluid_withAlpha(look->shade_color, look->edge);
    if (!scan->outline_only)
        Focal_FluidGlassVolume_init(volume, blob, look);
    Focal_FluidBlobTessellate(blob, 0.25f, glass_trapezoids, scan);
    glass_rimRow(scan, scan->previous_y + 1, NULL, 0);
    if (!scan->outline_only && scan->count != before && look->fill.a < 255 &&
        (look->blur > 0 || look->saturate != 1 || look->refraction > 0)) {
        glass_backdropMarker(blob, index * 2, scan->z - 1,
            Focal_Effects_backdropBegin(look->blur, look->saturate, scan->quality, look->refraction, look->thumb_refraction));
        glass_backdropMarker(blob, index * 2 + 1, scan->z + 1, Focal_Effects_backdropEnd());
    }
}

static void glass_paneShadow(const struct Focal_FluidShape *shape,
                               const struct Focal_FluidGlassLook *look, unsigned int pane, int z)
{
    /* group.ts's SHADOW_BANDS: widest first, adding only the opacity not
     * already supplied by the wider band. Rounded borders keep the work
     * independent of the pane's area and do not consume mesh storage. */
    static const float half[] = {8, 4.5f, 2};
    static const float strength[] = {0.08f, 0.16f, 0.27f};
    float previous = 0;
    for (unsigned int i = 0; i < 3 && look->shadow > 0; ++i) {
        const float target = look->shadow * strength[i];
        const Clay_Color color = Focal_Fluid_withAlpha(look->shade_color,
            (target - previous) / (1 - previous));
        previous = target;
        const unsigned short width = (unsigned short)(half[i] + 0.5f);
        CLAY(FOCAL_IDI("pane shadow", pane * 3 + i), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(shape->width + 2 * half[i]),
                                  CLAY_SIZING_FIXED(shape->height + 2 * half[i])}},
            .cornerRadius = CLAY_CORNER_RADIUS(shape->radius + half[i]),
            .border = {.color = color, .width = {width, width, width, width}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                .offset = {shape->x - half[i], shape->y - half[i] + 2}, .zIndex = z - 2},
        }) {}
    }
}

/* The contour builder and layout conversion run on the layout task. */
static struct Focal_FluidBlob group_blob;

static void glass_paintSurface(struct Focal_LayerPainter *painter, const void *context)
{
    const struct glass_surface *surface = context;
    if (Focal_FluidBlobBuild(&group_blob, surface->shapes, surface->count, surface->merge)) return;
    struct Focal_FluidGlassVolume volume;
    Focal_FluidGlassVolume_init(&volume, &group_blob, &surface->paint->look);
    struct glass_scan scan = {
        .painter = painter, .paint = *surface->paint, .volume = &volume,
        .gradient_limit = GLASS_VOLUME_GRADIENTS, .split_limit = GLASS_VOLUME_SPLITS,
    };
    glass_coveredContour(&scan, &group_blob);
    while (scan.strip_count) glass_flushStrip(&scan, scan.strip_count - 1);
}

static void glass_material(const struct glass_surface *surface, unsigned int i, int z)
{
    const struct Focal_FluidGlassLook *look = &surface->paint->look;
    const int filter = look->fill.a < 255 && (look->blur > 0 || look->saturate != 1 || look->refraction > 0);
    if (filter && surface->count == 1) {
        /* The filtered backdrop ends at the pane's rounded edge. Its
         * exterior hairline covers unfiltered pixels outside that edge. */
        const struct Focal_FluidShape *shape = surface->shapes;
        CLAY(FOCAL_IDI("pane backdrop", i), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(shape->width), CLAY_SIZING_FIXED(shape->height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {shape->x, shape->y}, .zIndex = z - 1},
            .custom = {.customData = Focal_Effects_backdrop((Clay_Color){0},
                (Clay_CornerRadius)CLAY_CORNER_RADIUS(shape->radius), look->blur, look->saturate, 1, look->refraction, look->thumb_refraction)},
        }) {}
    } else if (filter) {
        glass_backdropMarker(&group_blob, i * 2, z - 1,
            Focal_Effects_backdropBegin(look->blur, look->saturate, 1, look->refraction, look->thumb_refraction));
    }
    CLAY(FOCAL_IDI("glass material", i), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = z},
        .custom = {.customData = Focal_LayerLayout_paint(glass_paintSurface, surface, sizeof *surface)},
    }) {}
    if (filter && surface->count > 1) glass_backdropMarker(&group_blob, i * 2 + 1, z + 1, Focal_Effects_backdropEnd());
}

static void glass_groupContours(struct glass_group *group, int outline_only)
{
    struct Focal_FluidGlassVolume volume;
    if (!group->shape_count) return;
    struct glass_scan scan;
    scan.painter = NULL;
    scan.paint = group->paint;
    scan.outline = (Clay_Color){0};
    scan.volume = &volume;
    scan.quality = group->quality;
    scan.gradient_limit = (unsigned int)(group->quality * GLASS_VOLUME_GRADIENTS + 0.5f);
    scan.split_limit = (unsigned int)(group->quality * GLASS_VOLUME_SPLITS + 0.5f);
    scan.outline_only = outline_only;
    scan.hairline = !outline_only;
    scan.hairline_count = 0;
    /* Only initialized runs participate in the sweep. Leave the scratch
     * arrays alone so default glass doesn't clear outline storage per frame. */
    scan.count = scan.gradients = scan.splits = scan.previous_count = scan.above_count = 0;
    scan.previous_y = scan.z = 0;
    if (Focal_FluidBlobBuild(&group_blob, group->shapes, group->shape_count, group->merge) == 0 &&
        group_blob.loop_count &&
        (group_blob.neck_count || group_blob.loop_count != group->shape_count)) {
        if (!outline_only && scan.quality >= 1) {
            glass_material(&(struct glass_surface){
                group->shapes, &group->paint, group->shape_count, group->merge,
            }, 0, 0);
            glass_groupTints(group, &scan, &group_blob);
            return;
        }
        glass_drawContour(&scan, &volume, &group_blob, 0);
        if (scan.count) {
            if (!outline_only) glass_groupTints(group, &scan, &group_blob);
            return;
        }
    }

    /* After separation each pane samples its own material and casts its own shadow. */
    scan.hairline = 0;
    for (unsigned int i = 0; i < group->shape_count; ++i) {
        const struct Focal_FluidShape *shape = &group->shapes[i];
        scan.paint = group->paints[i];
        scan.z = (int)i * 4;
        if (Focal_FluidBlobBuild(&group_blob, shape, 1, 0) != 0) continue;
        if (!outline_only && scan.quality >= 1) {
            glass_paneShadow(shape, &scan.paint.look, i, scan.z);
            glass_material(&(struct glass_surface){shape, &group->paints[i], 1, 0}, i, scan.z);
        } else {
            glass_drawContour(&scan, &volume, &group_blob, i);
        }
    }
}

static void glass_groupSurface(const void *context)
{
    glass_groupContours((struct glass_group *)context, 0);
}

static void glass_groupOutline(const void *context)
{
    glass_groupContours((struct glass_group *)context, 1);
}

static int glass_groupPlace(void *context, uint16_t layer, double now_ms)
{
    struct glass_group *group = context;
    const uint16_t surface = group->surface ? Focal_Layer_index(group->surface) : FOCAL_LAYER_NONE;
    const uint16_t outline = group->outline ? Focal_Layer_index(group->outline) : FOCAL_LAYER_NONE;
    float left = FLUID_INFINITY, top = FLUID_INFINITY, right = -FLUID_INFINITY, bottom = -FLUID_INFINITY;
    (void)layer;
    (void)now_ms;
    if (surface == FOCAL_LAYER_NONE && outline == FOCAL_LAYER_NONE) return 0;
    group->shape_count = 0;
    for (unsigned int i = 0; i < group->pane_count; ++i) {
        const struct glass_pane *pane = &group->panes[i];
        Clay_BoundingBox box;
        if (!Focal_Layer_boundsIn(pane->id, group->id, &box) ||
            box.width <= 0.0f || box.height <= 0.0f) continue;
        const float width = Focal_Layer_width(pane->id);
        const unsigned int at = group->shape_count++;
        group->shapes[at] = (struct Focal_FluidShape){
            box.x, box.y, box.width, box.height, pane->radius * box.width / width,
        };
        group->paints[at] = pane->paint;
        left = fluid_min(left, box.x);
        top = fluid_min(top, box.y);
        right = fluid_max(right, box.x + box.width);
        bottom = fluid_max(bottom, box.y + box.height);
    }
    if (surface != FOCAL_LAYER_NONE) Focal_setLayerOpacity(surface, group->shape_count ? 1.0f : 0.0f);
    if (outline != FOCAL_LAYER_NONE) Focal_setLayerOpacity(outline, group->shape_count ? 1.0f : 0.0f);
    if (!group->shape_count) return 0;
    left = fluid_floor(left);
    top = fluid_floor(top);
    for (unsigned int i = 0; i < group->shape_count; ++i) {
        group->shapes[i].x -= left;
        group->shapes[i].y -= top;
    }
    const float width = fluid_ceil(right) - left, height = fluid_ceil(bottom) - top;
    if (surface != FOCAL_LAYER_NONE) {
        Focal_setLayerFrame(surface, left, top, width, height);
        Focal_Content_refresh(group->surface);
    }
    if (outline != FOCAL_LAYER_NONE) {
        Focal_setLayerFrame(outline, left, top, width, height);
        Focal_Content_refresh(group->outline);
    }
    return 0;
}

static struct glass_group *glass_group_for_pane(unsigned int depth)
{
    struct glass_group *group = glass_groupTop();
    return group && group->depth == depth && group->pane_count < FOCAL_FLUID_BLOB_SHAPES ? group : 0;
}

int Focal__FluidGlassGroup_acceptsPane(unsigned int depth)
{
    return glass_group_for_pane(depth) != 0;
}

uint32_t Focal__FluidGlassGroup_here(void)
{
    const struct glass_group *group = glass_groupTop();
    return group && group->depth == Focal__FluidGlass_depth() ? group->id : 0;
}

uint32_t Focal__FluidGlassGroup_pane(uint32_t id, unsigned int depth, float radius,
                                    const struct Focal_FluidGlassLook *look)
{
    struct glass_group *group = glass_group_for_pane(depth);
    if (!group) return 0;
    group->panes[group->pane_count++] = (struct glass_pane){id, radius, glass_paint(look)};
    return group->id;
}

void Focal_FluidGlassGroup_open(struct Focal_FluidGlassGroupProps props)
{
    const unsigned int preferences = Focal_accessibility();
    const int forced = (preferences & FOCAL_FORCED_COLORS) != 0;
    struct glass_group *group = 0;
    const Clay_ElementId id = FOCAL_ID("glass group");
    const Clay_ElementId surface = FOCAL_ID("glass surface");
    const Clay_ElementId outline = FOCAL_ID("glass outline");
    if (glass_group_depth < GLASS_GROUP_NESTING) {
        if (!Focal__FluidGlass_isFlat()) {
            FOCAL_COMPONENT(FluidGlassGroup) {
                group = FOCAL_STATE(struct glass_group);
            }
        }
        glass_group_stack[glass_group_depth] = group;
    }
    ++glass_group_depth;

    if (group) Focal_LayerLayout_openInline(id);
    else Clay__OpenElementWithId(id);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = group != NULL,
        .layout = {
            .sizing = {props.width ? CLAY_SIZING_FIXED(props.width) : CLAY_SIZING_FIT(0),
                       props.height ? CLAY_SIZING_FIXED(props.height) : CLAY_SIZING_FIT(0)},
            .padding = props.padding, .childGap = props.gap,
            .layoutDirection = props.column ? CLAY_TOP_TO_BOTTOM : CLAY_LEFT_TO_RIGHT,
        },
        .backgroundColor = forced ? (Clay_Color){0} : props.background,
        .cornerRadius = CLAY_CORNER_RADIUS(props.radius),
    });
    if (!group) return;
    struct Focal_FluidGlassGroup material = Focal_FluidGlassGroup_init(
        (struct Focal_FluidGlassGroupStyle){props.transparency, props.depth, props.merge, props.lens},
        props.dark);
    Focal__FluidGlass_filterLook(&material.look);
    group->id = id.id;
    group->surface = forced ? 0 : surface.id;
    group->outline = preferences & (FOCAL_FORCED_COLORS | FOCAL_INCREASED_CONTRAST) ? outline.id : 0;
    group->merge = props.no_merge ? 0 : (props.merge > 0 ? props.merge : FOCAL_FLUID_GROUP_MERGE);
#ifdef FOCAL_PREVIEW_COLOR_SCHEME
    group->merge = Focal_Preview_mergeDistance(group->merge);
#endif
    group->quality = Focal__FluidGlass_quality();
    group->paint = glass_paint(&material.look);
    group->depth = Focal__FluidGlass_depth();
    group->pane_count = 0;
    Focal_own(id.id, 0, 0, glass_groupPlace, group);
    if (group->surface) {
        Focal_Content(surface, glass_groupSurface, group, (Clay_ElementDeclaration){
            .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(1)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = group->outline ? -2 : -1},
        });
    }
    /* The outline has its own layout budget. A group keeps its shading
     * detail even when the contrasting stroke needs a span on each side. */
    if (group->outline) {
        Focal_Content(outline, glass_groupOutline, group, (Clay_ElementDeclaration){
            .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(1)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = -1},
        });
    }
}

void Focal_FluidGlassGroup_close(void)
{
    Clay__CloseElement();
    if (glass_groupTop()) Focal_LayerLayout_closeInline();
    if (glass_group_depth) --glass_group_depth;
}

#if FOCAL_PREVIEWS
#include "../preview/fluid_preview.h"
#include "../preview/preview_slider.h"

struct dock_preview {
    struct Focal_FluidMotion motion;
    struct fluid_preview_slider merge, quality;
    struct Focal_Theme theme;
    uint32_t stage;
    unsigned char split;
};

static int dock_move(void *context, uint16_t layer, double now_ms)
{
    struct dock_preview *dock = context;
    (void)layer;
    const int moving = Focal_FluidMotion_follow(&dock->motion, now_ms);
    Focal_relayout(dock);
    return moving;
}

static int dock_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct dock_preview *dock = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 0;
    dock->split = !dock->split;
    const float target[] = {dock->split ? 56 : 0, dock->split ? -40 : 0};
    Focal_FluidMotion_to(&dock->motion, target, 0, Focal_nowMs());
    Focal_startMotion(Focal_Layer_index(dock->stage));
    return 1;
}

static int dock_toggleEffects(void *context, const struct Focal_Gesture *gesture)
{
    struct dock_preview *dock = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED)
        return gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE;
    uint8_t *disabled = &dock->theme.material.disabled_glass_effects;
    *disabled = *disabled == FOCAL_GLASS_EFFECTS ? 0 : FOCAL_GLASS_EFFECTS;
    Focal_relayout(dock);
    return 1;
}

static int dock_toggleBackdrop(void *context, const struct Focal_Gesture *gesture)
{
    struct dock_preview *dock = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED)
        return gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE;
    dock->theme.material.disabled_glass_effects ^= FOCAL_GLASS_BACKDROP;
    Focal_relayout(dock);
    return 1;
}

static int dock_toggleMaterial(void *context, const struct Focal_Gesture *gesture)
{
    struct dock_preview *dock = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED)
        return gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE;
    dock->theme.material.look = dock->theme.material.look == FOCAL_MATERIAL_FUJIMOD
        ? sdk_preview_theme.material.look : FOCAL_MATERIAL_FUJIMOD;
    Focal_relayout(dock);
    return 1;
}

static void dock_switch(struct dock_preview *dock, Clay_ElementId id, float x, float y, Clay_String label,
                       int enabled, int (*tap)(void *, const struct Focal_Gesture *))
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(130), CLAY_SIZING_FIXED(36)},
                   .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = {32, 35, 42, 232},
        .cornerRadius = CLAY_CORNER_RADIUS(18),
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
        .interactive = enabled,
    }) {
        CLAY_TEXT(label, CLAY_TEXT_CONFIG({.fontSize = 16, .textColor = {215, 223, 235, 255}}));
    }
    if (enabled) Focal_Gesture_attach(id.id, FOCAL_GESTURE_TAP, 0, tap, dock);
}

static int dock_init(struct dock_preview *dock, enum Focal_MaterialLook look)
{
    if (dock->motion.count) return 0;
    dock->merge.value = FOCAL_FLUID_GROUP_MERGE;
    dock->quality = (struct fluid_preview_slider){.value = 100, .maximum = 100};
    dock->theme = sdk_preview_theme;
    dock->theme.material.look = look;
    const float start[] = {0, 0};
    const struct Focal_FluidSpringSet springs = {.shared = {0.6f, 0.3f, 0.3f}};
    return Focal_FluidMotion_init(&dock->motion, start, 2, &springs, 0.1f, 0, 0);
}

static void dock_render(struct dock_preview *dock)
{
    const Clay_ElementId stage = FOCAL_ID("dock stage");
    dock->stage = stage.id;
    /* The panes are laid out from the springs, so the owner follows. */
    Focal_FluidMotion_attach(&dock->motion, stage.id, 0, 1);
    Focal_Material_setGlassQuality(&dock->theme.material, dock->quality.value / 100.0f);
    FOCAL_FLUID_PREVIEW_PHOTO_PAGE(.padding = {30, 30, 18, 18},
        .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}) {
        FOCAL_LAYER(stage,
            .layout = {.sizing = {CLAY_SIZING_FIXED(600), CLAY_SIZING_FIXED(250)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}}) {
            FOCAL_THEME(&dock->theme) FOCAL_FLUID_GLASS_GROUP("dock", .width = 240, .height = 56,
                .radius = 28, .merge = dock->merge.value, .no_merge = dock->merge.value == 0,
                .transparency = 0.5f, .dark = 1) {
                CLAY(FOCAL_ID("slot bar"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(176), CLAY_SIZING_FIXED(56)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT},
                }) {
                    FOCAL_FLUID_GLASS("bar", .width = 176, .height = 56,
                        .radius = 28, .dark = 1) {
                        FOCAL_FLUID_GLASS_LABEL(.label = "BAR");
                    }
                }
                CLAY(FOCAL_ID("slot orb"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(56)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                        .offset = {184 + dock->motion.channels[0].position,
                                         dock->motion.channels[1].position}},
                }) {
                    FOCAL_FLUID_GLASS("orb", .width = 56, .height = 56,
                        .radius = 28, .dark = 1, .touchable = 1) {
                        FOCAL_FLUID_GLASS_LABEL(.label = "TAP");
                        Focal_Gesture_attach(FOCAL_ID("glass").id, FOCAL_GESTURE_TAP,
                                             0, dock_tap, dock);
                    }
                }
            }
            CLAY(FOCAL_ID("quality controls"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(304), CLAY_SIZING_FIXED(36)},
                    .padding = {.left = 12, .right = 10}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {153, 12}},
                .backgroundColor = {32, 35, 42, 232}, .cornerRadius = CLAY_CORNER_RADIUS(18),
            }) {
                FOCAL_KEYED("quality") fluid_preview_slider(&dock->quality, "Quality", "%", 110,
                    (Clay_FloatingElementConfig){0});
            }
            fluid_merge_slider(&dock->merge, 145, 192);
            const uint8_t disabled = dock->theme.material.disabled_glass_effects;
            const int effects = disabled != FOCAL_GLASS_EFFECTS;
            dock_switch(dock, FOCAL_ID("glass backdrop"), 7, 192,
                disabled & FOCAL_GLASS_BACKDROP ? CLAY_STRING("Backdrop off") : CLAY_STRING("Backdrop on"),
                effects, dock_toggleBackdrop);
            dock_switch(dock, FOCAL_ID("glass material"), 464, 12,
                dock->theme.material.look == FOCAL_MATERIAL_FUJIMOD
                    ? CLAY_STRING("Use Glass") : CLAY_STRING("Use FujiMod"),
                1, dock_toggleMaterial);
            dock_switch(dock, FOCAL_ID("glass effects"), 464, 192,
                effects ? CLAY_STRING("Effects on") : CLAY_STRING("Effects off"), 1, dock_toggleEffects);
        }
    }
    /* Motion lays out: the glass group merges its children's shapes in layout, content that changes each frame; V3c follow-up. */
    // NOLINTNEXTLINE(custom-focal-motion-relayout)
    Focal_own(stage.id, 0, dock_move, 0, dock);
}

FOCAL_PREVIEW("Two children sharing one surface", .component = "Fluid Glass", .photo = 1,
              .description = "Tap the circle to split and dock. Adjust the merge distance, the backdrop filter, or all material effects.",
              .height = 300) {
    (void)props;
    FOCAL_COMPONENT(GlassDockPreview) {
        struct dock_preview *dock = FOCAL_STATE(struct dock_preview);
        if (!dock) return;
        if (dock_init(dock, sdk_preview_theme.material.look)) return;
        dock_render(dock);
    }
}

FOCAL_PREVIEW("FujiMod material on a shared surface", .component = "Fluid Glass", .photo = 1,
              .description = "The shared dock and pane silhouette in the flat FujiMod material.",
              .height = 300) {
    (void)props;
    FOCAL_COMPONENT(GlassDockFujiModPreview) {
        struct dock_preview *dock = FOCAL_STATE(struct dock_preview);
        if (!dock) return;
        if (dock_init(dock, FOCAL_MATERIAL_FUJIMOD)) return;
        dock_render(dock);
    }
}
#endif
