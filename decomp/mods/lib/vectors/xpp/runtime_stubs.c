#include "../include/x70_vectors.h"
#include "include/xpp_vectors.h"
#include "xpp_gles.h"
#include "x70mod.h"
#if defined(XP4_TARGET)
#include <stddef.h>
extern void *malloc(size_t size);
extern void free(void *ptr);
#else
#include <stdlib.h>
#endif
#include <string.h>

#define XPP_GL_TEXTURE_2D 0x0de1
#define XPP_GL_TEXTURE_BINDING_2D 0x8069
#define XPP_GL_TEXTURE_MIN_FILTER 0x2801
#define XPP_GL_TEXTURE_MAG_FILTER 0x2800
#define XPP_GL_TEXTURE_WRAP_S 0x2802
#define XPP_GL_TEXTURE_WRAP_T 0x2803
#define XPP_GL_LINEAR 0x2601
#define XPP_GL_CLAMP_TO_EDGE 0x812f
#define XPP_GL_RGBA 0x1908
#define XPP_GL_ALPHA 0x1906
#define XPP_GL_UNSIGNED_BYTE 0x1401
#define XPP_GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define XPP_GL_UNPACK_ALIGNMENT 0x0cf5

/* The stock icon accessors resolve the split X-T20 resource table. */
extern unsigned short icon_width(unsigned int id);
extern unsigned short icon_height(unsigned int id);
extern unsigned int icon_kind(unsigned int id);
extern const void *icon_data(unsigned int id);

enum {
    GVFF_MAGIC = 0x46465647u,
    GVFF_HEADER_BYTES = 56u,
    GVFF_PAINT_BYTES = 36u,
    GVFF_PATH_BYTES = 52u,
    /* Capacities cover every record in the manifest-verified 2,781-entry
     * X-T20 catalog, with headroom over its maxima (369 paths, 358 paints,
     * 23 ramps, 10 stops, 893 segments, 2,573 flattened points). */
    GVFF_MAX_PATHS = 384u,
    GVFF_MAX_PAINTS = 384u,
    GVFF_MAX_RAMPS = 32u,
    GVFF_MAX_STOPS = 16u,
    GVFF_MAX_SEGMENTS = 1024u,
    GVFF_MAX_SUBPATHS = 128u,
    GVFF_MAX_POINTS = 3072u,
    GVFF_SAMPLES_Y = 4u,
    GVFF_MAX_SHADOW_PAD = 33u,
    GVFF_SHADOW_KERNEL_SIZE = GVFF_MAX_SHADOW_PAD * 2u + 1u,
    GVFF_MAX_PIXELS = X70_VECTORS_ARTWORK_PAGE + 2u
};

/* Scratch outside the executable region: the target's zero-filled data region on
 * X-Processor Pro; on X-Processor 4, where drawing starts after late start, a retained bulk
 * region (else the same zero-filled storage); plain BSS in host builds. */
#if defined(XPP_TARGET)
#define GVFF_SCRATCH(name) X70_DATA_REGION_ZERO(name)
#elif defined(XP4_TARGET)
#define GVFF_SCRATCH(name) X70_DATA_REGION_LATE(name)
#else
#define GVFF_SCRATCH(name)
#endif
/* The parsed-path tables: gvff_parse rewrites them whole for each resource, so
 * on a target with a bulk region (FM_XT20_BULK_REGION) they need no card
 * storage; the bulk-zero clear at settings start initializes them. */
#if defined(XPP_TARGET) && defined(FM_XT20_BULK_REGION)
#define GVFF_BULK_SCRATCH(name) X70_DATA_REGION_BULK(name)
#else
#define GVFF_BULK_SCRATCH(name) GVFF_SCRATCH(name)
#endif

struct gvff_path_view {
    const unsigned char *segments, *coordinates;
    unsigned int flags, blend, stroke_paint, fill_paint, dash;
    unsigned int fill_rule, line_join, line_cap, segment_count, coordinate_bytes;
    float stroke_width, miter_limit;
    float min_y, max_y;
    /* The flattened outline in gvff_subpaths; no subpaths: not flattened. */
    unsigned short first_subpath, subpath_count;
};

struct gvff_ramp_view {
    const unsigned char *stops;
    unsigned int count;
};

struct gvff_point { float x, y; };
struct gvff_subpath { unsigned int first, count, closed; };
struct gvff_crossing { float x; int winding; };
/* Per-segment stroke invariants, computed once per path/row pass. */
struct gvff_stroke_seg {
    float ax, ay, bx, by;        /* segment endpoints */
    float dx, dy;                /* b - a */
    float length2;               /* dx*dx + dy*dy */
    float low, high;             /* the t clamp bounds */
    float min_x, min_y, max_x, max_y; /* bbox expanded by radius + radius */
    unsigned char cap_first, cap_last; /* round-cap checks at a / b */
};

static struct gvff_path_view gvff_paths[GVFF_MAX_PATHS] GVFF_BULK_SCRATCH(gvff_paths);
static struct gvff_ramp_view gvff_ramps[GVFF_MAX_RAMPS] GVFF_SCRATCH(gvff_ramps);
static struct gvff_point gvff_points[GVFF_MAX_POINTS] GVFF_BULK_SCRATCH(gvff_points);
static struct gvff_subpath gvff_subpaths[GVFF_MAX_SUBPATHS] GVFF_SCRATCH(gvff_subpaths);
static struct gvff_crossing gvff_crossings[GVFF_MAX_POINTS] GVFF_BULK_SCRATCH(gvff_crossings);
static float gvff_coverage[GVFF_MAX_PIXELS] GVFF_SCRATCH(gvff_coverage);
/* Per-cell columns a stroke pass has already covered at each of its four
 * samples: bit 0..3 of gvff_stroke_mask[x]. */
static unsigned char gvff_stroke_mask[GVFF_MAX_PIXELS] GVFF_SCRATCH(gvff_stroke_mask);
unsigned char FM_vectors_upload_row[GVFF_MAX_PIXELS * 4u] GVFF_SCRATCH(FM_vectors_upload_row);
unsigned short FM_vectors_rgba4_upload_row[GVFF_MAX_PIXELS] GVFF_SCRATCH(FM_vectors_rgba4_upload_row);
static unsigned char gvff_shadow_alpha[GVFF_MAX_PIXELS] GVFF_SCRATCH(gvff_shadow_alpha);
static unsigned int gvff_path_count, gvff_ramp_count;
static const unsigned char *gvff_paints;
static float gvff_min_x, gvff_min_y, gvff_max_x, gvff_max_y;
static float gvff_canvas_w, gvff_canvas_h;
static float gvff_origin_x, gvff_origin_y;
static unsigned int gvff_cell_w;
static const void *gvff_cached_resource;
/* Filled entries of gvff_points and gvff_subpaths: the outlines kept for the
 * canvas and origin above, so a path is flattened once, not on every row. */
static unsigned int gvff_points_used, gvff_subpaths_used;

static unsigned int gvff_u32(const unsigned char *bytes)
{
    unsigned int value;
    memcpy(&value, bytes, sizeof value);
    return value;
}

static float gvff_float(const unsigned char *bytes)
{
    float value;
    memcpy(&value, bytes, sizeof value);
    return value;
}

static float gvff_min(float a, float b) { return a < b ? a : b; }
static float gvff_max(float a, float b) { return a > b ? a : b; }

static float gvff_sqrt(float value)
{
    if (value <= 0.0f) return 0.0f;
    float guess = value > 1.0f ? value : 1.0f;
    for (unsigned int i = 0; i < 10; ++i) guess = (guess + value / guess) * 0.5f;
    return guess;
}

/* A checked resource's header; nothing here is shared, so a task can read a
 * resource while another one draws. */
struct gvff_header_view {
    const unsigned char *paints;
    unsigned int path_count, paint_count, ramp_count, first_path;
    float min_x, min_y, max_x, max_y;
};

/* `ramps` takes the color ramps, 0 only checks them. */
static int gvff_read_header(const unsigned char *bytes, struct gvff_header_view *header,
                            struct gvff_ramp_view *ramps)
{
    unsigned int cursor = GVFF_HEADER_BYTES;
    if (!bytes || gvff_u32(bytes) != GVFF_MAGIC || gvff_u32(bytes + 0x10) != GVFF_HEADER_BYTES)
        return -1;
    header->path_count = gvff_u32(bytes + 0x14);
    header->paint_count = gvff_u32(bytes + 0x18);
    header->ramp_count = gvff_u32(bytes + 0x1c);
    if (header->path_count > GVFF_MAX_PATHS || header->paint_count > GVFF_MAX_PAINTS ||
        header->ramp_count > GVFF_MAX_RAMPS) return -1;
    for (unsigned int i = 0; i < header->ramp_count; ++i) {
        unsigned int stops = gvff_u32(bytes + cursor);
        if (stops > GVFF_MAX_STOPS) return -1;
        if (ramps) {
            ramps[i].count = stops;
            ramps[i].stops = bytes + cursor + 4u;
        }
        cursor += 4u + stops * 20u;
    }
    if (header->paint_count > (0x200000u - cursor) / GVFF_PAINT_BYTES) return -1;
    header->paints = bytes + cursor;
    header->first_path = cursor + header->paint_count * GVFF_PAINT_BYTES;
    header->min_x = gvff_min(gvff_float(bytes + 40u), gvff_float(bytes + 48u));
    header->max_x = gvff_max(gvff_float(bytes + 40u), gvff_float(bytes + 48u));
    header->min_y = gvff_min(gvff_float(bytes + 44u), gvff_float(bytes + 52u));
    header->max_y = gvff_max(gvff_float(bytes + 44u), gvff_float(bytes + 52u));
    return header->max_x > header->min_x && header->max_y > header->min_y ? 0 : -1;
}

/* The path at `*cursor`, which moves on to the next one. */
static int gvff_read_path(const unsigned char *bytes, unsigned int *cursor,
                          unsigned int paint_count, struct gvff_path_view *path)
{
    const unsigned char *record = bytes + *cursor;
    unsigned int seg_count, coord_bytes, seg_bytes, expected = 0;
    if (*cursor > 0x200000u - GVFF_PATH_BYTES) return -1;
    path->flags = gvff_u32(record);
    path->blend = gvff_u32(record + 8u);
    path->stroke_paint = gvff_u32(record + 12u);
    path->fill_paint = gvff_u32(record + 16u);
    path->dash = gvff_u32(record + 20u);
    path->fill_rule = gvff_u32(record + 24u);
    path->line_join = gvff_u32(record + 28u);
    path->line_cap = gvff_u32(record + 32u);
    path->stroke_width = gvff_float(record + 36u);
    path->miter_limit = gvff_float(record + 40u);
    seg_count = gvff_u32(record + 44u);
    coord_bytes = gvff_u32(record + 48u);
    if ((path->flags & ~3u) || seg_count > GVFF_MAX_SEGMENTS ||
        coord_bytes > GVFF_MAX_SEGMENTS * 24u) return -1;
    *cursor += GVFF_PATH_BYTES;
    seg_bytes = (seg_count & ~3u) + 4u;
    if (*cursor > 0x200000u - seg_bytes - coord_bytes) return -1;
    path->segments = bytes + *cursor;
    path->segment_count = seg_count;
    path->coordinate_bytes = coord_bytes;
    path->first_subpath = path->subpath_count = 0;
    *cursor += seg_bytes;
    path->coordinates = bytes + *cursor;
    for (unsigned int j = 0; j < seg_count; ++j) {
        unsigned int code = path->segments[j];
        unsigned int pairs = code == 12u ? 3u : code == 2u || code == 4u ? 1u : 0u;
        if (!pairs && code != 0u) return -1;
        expected += pairs * 8u;
    }
    if (expected != coord_bytes ||
        ((path->flags & 1u) && path->stroke_paint >= paint_count) ||
        ((path->flags & 2u) && path->fill_paint >= paint_count)) return -1;
    /* Cubics stay inside their control-point bounds. Skip fill
     * paths outside the scanline before flattening them. */
    if (coord_bytes) {
        path->min_y = path->max_y = gvff_float(path->coordinates + 4u);
        for (unsigned int j = 12u; j < coord_bytes; j += 8u) {
            float y = gvff_float(path->coordinates + j);
            path->min_y = gvff_min(path->min_y, y);
            path->max_y = gvff_max(path->max_y, y);
        }
    }
    *cursor += coord_bytes;
    return 0;
}

/* Fill the drawing task's tables. */
static int gvff_parse(const void *resource)
{
    struct gvff_header_view header;
    if (gvff_read_header(resource, &header, gvff_ramps)) return -1;
    gvff_path_count = header.path_count;
    gvff_ramp_count = header.ramp_count;
    gvff_points_used = gvff_subpaths_used = 0;
    gvff_paints = header.paints;
    unsigned int cursor = header.first_path;
    for (unsigned int i = 0; i < header.path_count; ++i)
        if (gvff_read_path(resource, &cursor, header.paint_count, &gvff_paths[i])) return -1;
    gvff_min_x = header.min_x;
    gvff_max_x = header.max_x;
    gvff_min_y = header.min_y;
    gvff_max_y = header.max_y;
    return 0;
}

int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width_out)
{
    /* Stock and mod icons share the 0xff id space. The stock getters refuse
     * every id above the card's last icon (the mod icon table raises that
     * bound), so their kind and size answer is the validity test; an old
     * 0xadc literal here predated the mod icons and rejected every badge
     * from 0xff000ae0 up, failing the page that showed one. */
    if (!width_out || !height || (id >> 24) != 0xffu ||
        height > X70_VECTORS_MAX_SIZE) return -1;
    unsigned int kind = icon_kind(id);
    unsigned int native_width = icon_width(id), native_height = icon_height(id);
    if ((kind != 1u && kind != 2u) || !native_width || !native_height) return -1;
    *width_out = (native_width * height + native_height / 2u) / native_height;
    return *width_out ? 0 : -1;
}

static struct gvff_point gvff_transform(float x, float y)
{
    return (struct gvff_point){
        (x - gvff_min_x) * gvff_canvas_w / (gvff_max_x - gvff_min_x) - gvff_origin_x,
        (gvff_max_y - y) * gvff_canvas_h / (gvff_max_y - gvff_min_y) - gvff_origin_y};
}

static void gvff_forget_outlines(void)
{
    for (unsigned int i = 0; i < gvff_path_count; ++i) gvff_paths[i].subpath_count = 0;
    gvff_points_used = gvff_subpaths_used = 0;
}

/* Flatten behind the outlines already kept. -1 when the path is malformed or
 * does not fit there. */
static int gvff_flatten_behind(struct gvff_path_view *path)
{
    const unsigned int first_point = gvff_points_used, first_subpath = gvff_subpaths_used;
    unsigned int point_count = first_point, subpath_count = first_subpath, coordinate = 0;
    struct gvff_point current = {0.0f, 0.0f};
    for (unsigned int i = 0; i < path->segment_count; ++i) {
        unsigned int code = path->segments[i];
        if (code == 2u) {
            if (subpath_count >= GVFF_MAX_SUBPATHS || point_count >= GVFF_MAX_POINTS) return -1;
            struct gvff_point start = {gvff_float(path->coordinates + coordinate),
                                       gvff_float(path->coordinates + coordinate + 4u)};
            coordinate += 8u;
            gvff_subpaths[subpath_count++] = (struct gvff_subpath){point_count, 1u, 0u};
            gvff_points[point_count++] = current = start;
        } else if (code == 4u) {
            if (subpath_count == first_subpath || point_count >= GVFF_MAX_POINTS) return -1;
            gvff_points[point_count++] = current = (struct gvff_point){
                gvff_float(path->coordinates + coordinate),
                gvff_float(path->coordinates + coordinate + 4u)};
            coordinate += 8u;
            ++gvff_subpaths[subpath_count - 1u].count;
        } else if (code == 12u) {
            if (subpath_count == first_subpath || point_count + 8u > GVFF_MAX_POINTS) return -1;
            struct gvff_point origin = current;
            struct gvff_point c1 = {gvff_float(path->coordinates + coordinate),
                                    gvff_float(path->coordinates + coordinate + 4u)};
            struct gvff_point c2 = {gvff_float(path->coordinates + coordinate + 8u),
                                    gvff_float(path->coordinates + coordinate + 12u)};
            struct gvff_point end = {gvff_float(path->coordinates + coordinate + 16u),
                                     gvff_float(path->coordinates + coordinate + 20u)};
            coordinate += 24u;
            for (unsigned int step = 1; step <= 8u; ++step) {
                float t = (float)step / 8.0f, q = 1.0f - t;
                gvff_points[point_count++] = (struct gvff_point){
                    q*q*q*origin.x + 3.0f*q*q*t*c1.x + 3.0f*q*t*t*c2.x + t*t*t*end.x,
                    q*q*q*origin.y + 3.0f*q*q*t*c1.y + 3.0f*q*t*t*c2.y + t*t*t*end.y};
                ++gvff_subpaths[subpath_count - 1u].count;
            }
            current = end;
        } else if (code == 0u) {
            if (subpath_count == first_subpath) return -1;
            gvff_subpaths[subpath_count - 1u].closed = 1u;
        }
    }
    if (coordinate != path->coordinate_bytes) return -1;
    for (unsigned int i = first_point; i < point_count; ++i)
        gvff_points[i] = gvff_transform(gvff_points[i].x, gvff_points[i].y);
    path->first_subpath = (unsigned short)first_subpath;
    path->subpath_count = (unsigned short)(subpath_count - first_subpath);
    gvff_points_used = point_count;
    gvff_subpaths_used = subpath_count;
    return (int)path->subpath_count;
}

static int gvff_flatten(struct gvff_path_view *path)
{
    if (path->subpath_count) return path->subpath_count;
    int subpaths = gvff_flatten_behind(path);
    if (subpaths >= 0 || !gvff_points_used) return subpaths;
    /* No room behind the others: start over with this path alone. */
    gvff_forget_outlines();
    return gvff_flatten_behind(path);
}

static int gvff_floor(float value)
{
    int result = (int)value;
    return (float)result > value ? result - 1 : result;
}

static int gvff_ceil(float value)
{
    int result = (int)value;
    return (float)result < value ? result + 1 : result;
}

static void gvff_add_span(float left, float right)
{
    if (right <= 0.0f || left >= (float)gvff_cell_w) return;
    left = gvff_max(0.0f, left);
    right = gvff_min((float)gvff_cell_w, right);
    int first = gvff_floor(left), last = gvff_ceil(right);
    for (int x = first; x < last; ++x) {
        float overlap = gvff_min(right, (float)x + 1.0f) - gvff_max(left, (float)x);
        if (overlap > 0.0f) gvff_coverage[x] += overlap * (255.0f / GVFF_SAMPLES_Y);
    }
}

static unsigned int gvff_fill_coverage(const struct gvff_path_view *path,
                                       unsigned int subpath_count,
                                       unsigned int output_y)
{
    memset(gvff_coverage, 0, gvff_cell_w * sizeof gvff_coverage[0]);
    for (unsigned int sy = 0; sy < GVFF_SAMPLES_Y; ++sy) {
        float y = (float)output_y + ((float)sy + 0.5f) / GVFF_SAMPLES_Y;
        unsigned int crossings = 0;
        for (unsigned int p = 0; p < subpath_count; ++p) {
            const struct gvff_subpath *sub = &gvff_subpaths[path->first_subpath + p];
            if (sub->count < 2u) continue;
            for (unsigned int i = 0; i < sub->count; ++i) {
                struct gvff_point a = gvff_points[sub->first + i];
                struct gvff_point b = gvff_points[sub->first + ((i + 1u) % sub->count)];
                if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
                    if (crossings >= GVFF_MAX_POINTS) return 0;
                    float x = a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y);
                    gvff_crossings[crossings++] = (struct gvff_crossing){x, b.y > a.y ? 1 : -1};
                }
            }
        }
        for (unsigned int i = 1; i < crossings; ++i) {
            struct gvff_crossing value = gvff_crossings[i];
            unsigned int j = i;
            while (j && gvff_crossings[j - 1u].x > value.x) {
                gvff_crossings[j] = gvff_crossings[j - 1u];
                --j;
            }
            gvff_crossings[j] = value;
        }
        int winding = 0, inside = 0;
        float begin = 0.0f;
        for (unsigned int i = 0; i < crossings; ++i) {
            int before = path->fill_rule == 0x1900u ? inside : winding != 0;
            if (path->fill_rule == 0x1900u) inside ^= 1;
            else winding += gvff_crossings[i].winding;
            int after = path->fill_rule == 0x1900u ? inside : winding != 0;
            if (!before && after) begin = gvff_crossings[i].x;
            else if (before && !after) gvff_add_span(begin, gvff_crossings[i].x);
        }
    }
    return gvff_cell_w;
}

static int gvff_stroke_segment_hit(const struct gvff_stroke_seg *seg,
                                   float x, float y, float radius2)
{
    /* A sample outside the segment bbox expanded by radius + radius cannot
     * hit: the capsule (stroke plus square/round caps) stays inside it. */
    if (x < seg->min_x || x > seg->max_x || y < seg->min_y || y > seg->max_y) return 0;
    float t = seg->length2 ? ((x - seg->ax)*seg->dx + (y - seg->ay)*seg->dy) / seg->length2 : 0.0f;
    if (t < seg->low) t = seg->low;
    if (t > seg->high) t = seg->high;
    float px = x - (seg->ax + t * seg->dx), py = y - (seg->ay + t * seg->dy);
    if (px*px + py*py <= radius2) return 1;
    if (seg->cap_first &&
        (x - seg->ax)*(x - seg->ax)+(y - seg->ay)*(y - seg->ay) <= radius2) return 1;
    if (seg->cap_last &&
        (x - seg->bx)*(x - seg->bx)+(y - seg->by)*(y - seg->by) <= radius2) return 1;
    return 0;
}

/* Mark only the row and columns each segment can touch. Streaming the
 * segments keeps work and scratch bounded even for a long stock wordmark. */
static void gvff_stroke_coverage(const struct gvff_path_view *path,
                                unsigned int output_y, unsigned int subpath_count,
                                float radius)
{
    const float y0 = (float)output_y + 0.25f;
    const float y1 = (float)output_y + 0.75f;
    const float radius2 = radius * radius;
    const float padding = radius + radius;
    memset(gvff_stroke_mask, 0, gvff_cell_w);
    for (unsigned int p = 0; p < subpath_count; ++p) {
        const struct gvff_subpath *sub = &gvff_subpaths[path->first_subpath + p];
        if (sub->count < 2u) continue;
        unsigned int count = sub->closed ? sub->count : sub->count - 1u;
        for (unsigned int i = 0; i < count; ++i) {
            struct gvff_point a = gvff_points[sub->first + i];
            struct gvff_point b = gvff_points[sub->first + ((i + 1u) % sub->count)];
            float min_y = gvff_min(a.y, b.y) - padding;
            float max_y = gvff_max(a.y, b.y) + padding;
            if (y1 < min_y || y0 > max_y) continue;
            float dx = b.x - a.x, dy = b.y - a.y, length2 = dx*dx + dy*dy;
            int first = !sub->closed && i == 0u;
            int last = !sub->closed && i + 1u == count;
            float extension = length2 ? radius / gvff_sqrt(length2) : 0.0f;
            const struct gvff_stroke_seg seg = {
                .ax = a.x, .ay = a.y, .bx = b.x, .by = b.y,
                .dx = dx, .dy = dy, .length2 = length2,
                .low = first && path->line_cap == 0x1702u ? -extension : 0.0f,
                .high = last && path->line_cap == 0x1702u ? 1.0f + extension : 1.0f,
                .min_x = gvff_min(a.x, b.x) - padding, .max_x = gvff_max(a.x, b.x) + padding,
                .min_y = min_y, .max_y = max_y,
                .cap_first = first && path->line_cap == 0x1701u,
                .cap_last = last && path->line_cap == 0x1701u,
            };
            int x0 = gvff_floor(seg.min_x - 0.75f), x1 = gvff_ceil(seg.max_x);
            if (x0 < 0) x0 = 0;
            if (x1 > (int)gvff_cell_w) x1 = (int)gvff_cell_w;
            for (int x = x0; x < x1; ++x) {
                unsigned char bits = gvff_stroke_mask[x];
                for (unsigned int sy = 0; sy < 2u; ++sy) {
                    float y = sy ? y1 : y0;
                    for (unsigned int sx = 0; sx < 2u; ++sx) {
                        unsigned char bit = (unsigned char)(1u << (sy * 2u + sx));
                        if (!(bits & bit) && gvff_stroke_segment_hit(&seg,
                                (float)x + ((float)sx + 0.5f) * 0.5f, y, radius2))
                            bits |= bit;
                    }
                }
                gvff_stroke_mask[x] = bits;
            }
        }
    }
    for (unsigned int x = 0; x < gvff_cell_w; ++x) {
        unsigned int bits = gvff_stroke_mask[x];
        unsigned int covered = (bits & 1u) + ((bits >> 1) & 1u) +
            ((bits >> 2) & 1u) + ((bits >> 3) & 1u);
        gvff_coverage[x] = (float)covered * (255.0f / 4.0f);
    }
}

static void gvff_paint_color(unsigned int paint_index, float x, float y, float rgba[4])
{
    const unsigned char *record = gvff_paints + paint_index * GVFF_PAINT_BYTES;
    unsigned int kind = gvff_u32(record + 4u);
    float parameter[5];
    for (unsigned int i = 0; i < 5u; ++i) parameter[i] = gvff_float(record + 8u + i * 4u);
    if (kind == 0x1b00u) {
        for (unsigned int i = 0; i < 4u; ++i) rgba[i] = parameter[i];
        return;
    }
    unsigned int ramp_index = gvff_u32(record + 28u);
    if ((kind != 0x1b01u && kind != 0x1b02u) || ramp_index >= gvff_ramp_count ||
        !gvff_ramps[ramp_index].count) {
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.0f;
        return;
    }
    float t = 0.0f;
    if (kind == 0x1b01u) {
        float dx = parameter[2] - parameter[0], dy = parameter[3] - parameter[1];
        float length2 = dx*dx + dy*dy;
        t = length2 ? ((x-parameter[0])*dx + (y-parameter[1])*dy) / length2 : 0.0f;
    } else {
        float dx = x - parameter[2], dy = y - parameter[3];
        float radius = parameter[4];
        t = radius > 0.0f ? gvff_sqrt(dx*dx + dy*dy) / radius : 0.0f;
    }
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    const struct gvff_ramp_view *ramp = &gvff_ramps[ramp_index];
    float before[5] = {0}, after[5] = {0};
    int have_after = 0;
    for (unsigned int i = 0; i < ramp->count; ++i) {
        const unsigned char *stop = ramp->stops + i * 20u;
        float offset = gvff_float(stop);
        if (i == 0u || offset <= t) {
            for (unsigned int c = 0; c < 4u; ++c) before[c] = gvff_float(stop + 4u + c * 4u);
            before[4] = offset;
        }
        if (offset >= t) {
            for (unsigned int c = 0; c < 4u; ++c) after[c] = gvff_float(stop + 4u + c * 4u);
            after[4] = offset;
            have_after = 1;
            break;
        }
    }
    if (!have_after)
        for (unsigned int c = 0; c < 5u; ++c) after[c] = before[c];
    float fraction = after[4] > before[4] ? (t - before[4]) / (after[4] - before[4]) : 0.0f;
    for (unsigned int c = 0; c < 4u; ++c) rgba[c] = before[c] + (after[c] - before[c]) * fraction;
}

static void gvff_blend_pixel(unsigned char *pixel, const float source[4], float coverage,
                             unsigned int blend)
{
    float alpha = source[3] * coverage / 255.0f;
    float destination_alpha = (float)pixel[3] / 255.0f;
    float result_alpha = blend == 0u ? alpha + destination_alpha * (1.0f - coverage / 255.0f) :
        alpha + destination_alpha * (1.0f - alpha);
    if (result_alpha <= 0.0f) {
        memset(pixel, 0, 4);
        return;
    }
    for (unsigned int c = 0; c < 3u; ++c) {
        float destination = (float)pixel[c] / 255.0f;
        float value = blend == 0u ? source[c] * coverage / 255.0f + destination * (1.0f - coverage / 255.0f) :
            source[c] * alpha + destination * destination_alpha * (1.0f - alpha);
        if (blend != 0u) value /= result_alpha;
        value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
        pixel[c] = (unsigned char)(value * 255.0f + 0.5f);
    }
    result_alpha = result_alpha < 0.0f ? 0.0f : result_alpha > 1.0f ? 1.0f : result_alpha;
    pixel[3] = (unsigned char)(result_alpha * 255.0f + 0.5f);
}

static void gvff_draw_painted_row(const struct gvff_path_view *path,
                                  unsigned int paint_index, unsigned int y,
                                  unsigned int blend, unsigned char *row)
{
    float scale_x = gvff_canvas_w / (gvff_max_x - gvff_min_x);
    float scale_y = gvff_canvas_h / (gvff_max_y - gvff_min_y);
    for (unsigned int x = 0; x < gvff_cell_w; ++x) {
        float coverage = gvff_coverage[x];
        if (coverage <= 0.0f) continue;
        float source_x = gvff_min_x + (gvff_origin_x + (float)x + 0.5f) / scale_x;
        float source_y = gvff_max_y - (gvff_origin_y + (float)y + 0.5f) / scale_y;
        float source[4];
        gvff_paint_color(paint_index, source_x, source_y, source);
        gvff_blend_pixel(row + (x + 1u) * 4u, source,
                         coverage > 255.0f ? 255.0f : coverage, blend);
    }
    (void)path;
}

/* Render one top-down row into RGBA8. Exported for the host reference tests. */
static int raster_gvff_row(const void *resource, unsigned int first_path, unsigned int canvas_width,
                                unsigned int canvas_height, unsigned int origin_x,
                                unsigned int origin_y, unsigned int cell_width,
                                unsigned int cell_height, unsigned int row_index,
                                unsigned char *rgba)
{
    if (!rgba || !canvas_width || !canvas_height || !cell_width || !cell_height ||
        cell_width > X70_VECTORS_MAX_SIZE || cell_height > X70_VECTORS_MAX_SIZE ||
        row_index >= cell_height + 2u) return -1;
    /* The row callback is invoked once per atlas row, so keep the parsed
     * tables while the same vector is streamed into the texture instead of
     * reparsing the complete GVFF for every row. Row 0 starts a new drawing:
     * another resource can lie at the same address by then. */
    if (!resource) return -1;
    if (!row_index || resource != gvff_cached_resource) {
        gvff_cached_resource = 0;
        if (gvff_parse(resource)) return -1;
        gvff_cached_resource = resource;
    }
    if (gvff_canvas_w != (float)canvas_width || gvff_canvas_h != (float)canvas_height ||
        gvff_origin_x != (float)origin_x || gvff_origin_y != (float)origin_y) {
        gvff_forget_outlines();
        gvff_canvas_w = (float)canvas_width;
        gvff_canvas_h = (float)canvas_height;
        gvff_origin_x = (float)origin_x;
        gvff_origin_y = (float)origin_y;
    }
    gvff_cell_w = cell_width;
    memset(rgba, 0, (cell_width + 2u) * 4u);
    if (!row_index || row_index + 1u == cell_height + 2u) return 0;
    unsigned int y = row_index - 1u;
    const float y_scale = gvff_canvas_h / (gvff_max_y - gvff_min_y);
    for (unsigned int i = first_path; i < gvff_path_count; ++i) {
        struct gvff_path_view *path = &gvff_paths[i];
        if (!path->flags) continue;
        if (path->flags == 2u && path->coordinate_bytes) {
            const float top = (gvff_max_y - path->max_y) * y_scale - gvff_origin_y;
            const float bottom = (gvff_max_y - path->min_y) * y_scale - gvff_origin_y;
            if (top >= (float)y + 1.0f || bottom <= (float)y) continue;
        }
        int subpaths = gvff_flatten(path);
        if (subpaths <= 0) return -1;
        if ((path->flags & 2u) && path->fill_rule != 0x1900u && path->fill_rule != 0x1901u)
            return -1;
        if (path->flags & 2u) {
            (void)gvff_fill_coverage(path, (unsigned int)subpaths, y);
            gvff_draw_painted_row(path, path->fill_paint, y, path->blend, rgba);
        }
        if (path->flags & 1u) {
            if (path->dash != 0x29au) return -1;
            float radius = path->stroke_width * (gvff_canvas_w / (gvff_max_x - gvff_min_x) +
                gvff_canvas_h / (gvff_max_y - gvff_min_y)) * 0.25f;
            gvff_stroke_coverage(path, y, (unsigned int)subpaths, radius);
            gvff_draw_painted_row(path, path->stroke_paint, y, path->blend, rgba);
        }
    }
    return 0;
}

int xpp_vectors_raster_gvff_row(const void *resource, unsigned int canvas_width,
                                unsigned int canvas_height, unsigned int origin_x,
                                unsigned int origin_y, unsigned int cell_width,
                                unsigned int cell_height, unsigned int row_index,
                                unsigned char *rgba)
{
    return raster_gvff_row(resource, 0, canvas_width, canvas_height, origin_x, origin_y,
                           cell_width, cell_height, row_index, rgba);
}

int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                           unsigned int canvas_width, unsigned int canvas_height,
                           unsigned int *left, unsigned int *top,
                           unsigned int *right, unsigned int *bottom)
{
    const void *resource = icon_data(id);
    if (!left || !top || !right || !bottom || !height || !canvas_width || !canvas_height ||
        (icon_kind(id) != 1u && icon_kind(id) != 2u)) return -1;
    /* The menu's task measures icons while the display's task draws others:
     * read the resource without the drawing tables. */
    struct gvff_header_view header;
    if (gvff_read_header(resource, &header, 0)) return -1;
    unsigned int cursor = header.first_path;
    float ink_left = 0.0f, ink_top = 0.0f, ink_right = 0.0f, ink_bottom = 0.0f;
    int painted = 0;
    for (unsigned int i = 0; i < header.path_count; ++i) {
        struct gvff_path_view view;
        const struct gvff_path_view *const path = &view;
        if (gvff_read_path(resource, &cursor, header.paint_count, &view)) return -1;
        if (!(path->flags & 3u)) continue;
        unsigned int coordinate = 0;
        for (unsigned int j = 0; j < path->segment_count; ++j) {
            unsigned int code = path->segments[j];
            unsigned int count = code == 12u ? 3u : code == 2u || code == 4u ? 1u : 0u;
            for (unsigned int k = 0; k < count; ++k, coordinate += 8u) {
                float x = gvff_float(path->coordinates + coordinate);
                float y = gvff_float(path->coordinates + coordinate + 4u);
                if (!painted) { ink_left = ink_right = x; ink_top = ink_bottom = y; painted = 1; }
                else {
                    ink_left = gvff_min(ink_left, x); ink_right = gvff_max(ink_right, x);
                    ink_top = gvff_min(ink_top, y); ink_bottom = gvff_max(ink_bottom, y);
                }
            }
        }
        if (path->flags & 1u) {
            float extent = path->stroke_width * 0.5f;
            if (path->line_join == 0x1800u && path->miter_limit > 1.0f && path->miter_limit < 8.0f)
                extent *= path->miter_limit;
            ink_left -= extent; ink_right += extent; ink_top -= extent; ink_bottom += extent;
        }
    }
    if (!painted) return -1;
    float sx = (float)canvas_width / (header.max_x - header.min_x);
    float sy = (float)canvas_height / (header.max_y - header.min_y);
    int x0 = gvff_floor((ink_left - header.min_x) * sx) - 1;
    int x1 = gvff_ceil((ink_right - header.min_x) * sx) + 1;
    int y0 = gvff_floor((header.max_y - ink_bottom) * sy) - 1;
    int y1 = gvff_ceil((header.max_y - ink_top) * sy) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)canvas_width) x1 = (int)canvas_width;
    if (y1 > (int)canvas_height) y1 = (int)canvas_height;
    if (x1 <= x0 || y1 <= y0) return -1;
    *left = (unsigned int)x0; *top = (unsigned int)y0;
    *right = (unsigned int)x1; *bottom = (unsigned int)y1;
    return 0;
}

static struct x70_vectors *active_stock_vectors;
static xpp_vectors_stock_prepare_fn active_stock_prepare;

static int draw_stock_vectors(const struct x70_vector *entries,
                              unsigned int count, unsigned int page)
{
    if (!entries || !active_stock_vectors) return -1;
    for (unsigned int i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        if (entry->page != page) continue;
        unsigned int canvas_width = entry->canvas_w ? entry->canvas_w : entry->w;
        unsigned int canvas_height = entry->canvas_h ? entry->canvas_h : entry->h;
        const void *resource = icon_data(entry->id);
        /* One entry is rasterized at a time; its prepared copy lives here
         * until every row is uploaded. */
        static unsigned int prepared_copy[1024];
        if (!resource) return -1;
        unsigned int first_path = 0;
        if (active_stock_prepare) {
            const void *prepared = resource;
            if (active_stock_prepare(entry->id, resource, prepared_copy,
                                     sizeof prepared_copy, &prepared, &first_path) || !prepared)
                return -1;
            resource = prepared;
            /* Every prepared copy shares one address: parse it afresh. */
            gvff_cached_resource = 0;
        }
        for (unsigned int row = 0; row < (unsigned int)entry->h + 2u; ++row) {
            if (raster_gvff_row(resource, first_path, canvas_width, canvas_height,
                    entry->origin_x, entry->origin_y, entry->w, entry->h, row,
                    FM_vectors_upload_row) ||
                xpp_vectors_upload_rgba_row(active_stock_vectors, entry,
                    FM_vectors_upload_row, (unsigned int)entry->w + 2u, row)) return -1;
        }
    }
    return 0;
}

struct gvff_stock_shadow_source {
    const void *resource;
    unsigned int canvas_width, canvas_height, width, height;
};

static int stock_shadow_read_alpha(void *opaque, unsigned int row,
                                   unsigned char *alpha)
{
    const struct gvff_stock_shadow_source *source = opaque;
    if (!source || row >= source->height || !alpha ||
        xpp_vectors_raster_gvff_row(source->resource, source->canvas_width,
            source->canvas_height, 0, 0, source->width, source->height,
            row + 1u, FM_vectors_upload_row)) return -1;
    for (unsigned int x = 0; x < source->width; ++x)
        alpha[x] = FM_vectors_upload_row[(x + 1u) * 4u + 3u];
    return 0;
}

static int draw_stock_shadow_vectors(const struct x70_vector *entries,
                                     unsigned int count, unsigned int page)
{
    if (!entries || !active_stock_vectors) return -1;
    for (unsigned int i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        if (entry->page != page) continue;
        unsigned int source_id = x70_vectors_shadow_source(entry->id);
        unsigned int pad = (x70_vectors_shadow_padding(entry->id) + 1u) / 2u;
        struct gvff_stock_shadow_source source = {0};
        if (!source_id || (source_id >> 24) != 0xffu || !pad ||
            entry->w <= 2u * pad || entry->h <= 2u * pad) return -1;
        source.resource = icon_data(source_id);
        source.width = (unsigned int)entry->w - 2u * pad;
        source.height = (unsigned int)entry->h - 2u * pad;
        if (!source.resource || x70_vectors_measure(source_id, source.height,
                &source.canvas_width)) return -1;
        source.canvas_height = source.height;
        if (xpp_vectors_render_shadow_rows(active_stock_vectors, entry,
                source.width, source.height, x70_vectors_shadow_radius(entry->id),
                stock_shadow_read_alpha, &source)) return -1;
    }
    return 0;
}

int x70_vectors_render_shadow_with(struct x70_vectors *vectors,
                                   const struct x70_vector *entries,
                                   unsigned int count, x70_vectors_draw_fn draw)
{
    if (!vectors || !entries || !count || !draw) return -1;
    for (unsigned int page = 0; page < X70_VECTORS_PAGES; ++page) {
        unsigned int has_entries = 0;
        for (unsigned int i = 0; i < count; ++i)
            if (entries[i].page == page) { has_entries = 1; break; }
        if (has_entries && draw(entries, count, page)) return -1;
    }
    return 0;
}

int xpp_vectors_ensure_stock_with(struct x70_vectors *vectors,
                                  const struct x70_vector_request *requests,
                                  unsigned int count, unsigned int height,
                                  xpp_vectors_stock_prepare_fn prepare)
{
    int result;
    if (!vectors || (count && !requests) || count > X70_VECTORS_MAX || active_stock_vectors)
        return -1;
    for (unsigned int i = 0; i < count; ++i)
        if ((requests[i].id >> 24) != 0xffu) return -1;
    active_stock_vectors = vectors;
    active_stock_prepare = prepare;
    result = x70_vectors_ensure_painted_with(vectors, requests, count, height,
                                            x70_vectors_measure, draw_stock_vectors);
    active_stock_prepare = 0;
    active_stock_vectors = 0;
    return result;
}

int xpp_vectors_ensure_stock(struct x70_vectors *vectors, const unsigned int *ids,
                             unsigned int count, unsigned int height)
{
    struct x70_vector_request requests[X70_VECTORS_MAX];
    if ((count && !ids) || count > X70_VECTORS_MAX) return -1;
    for (unsigned int i = 0; i < count; ++i)
        requests[i] = (struct x70_vector_request){.id = ids[i]};
    return xpp_vectors_ensure_stock_with(vectors, requests, count, height, 0);
}

int xpp_vectors_ensure_stock_shadow(struct x70_vectors *vectors,
                                    const unsigned int *ids,
                                    unsigned int count, unsigned int height)
{
    int result;
    if (!vectors || (count && !ids) || active_stock_vectors) return -1;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int source = x70_vectors_shadow_source(ids[i]);
        if (!source || (source >> 24) != 0xffu) return -1;
    }
    active_stock_vectors = vectors;
    result = x70_vectors_ensure_shadow_with(vectors, ids, count, height,
        x70_vectors_measure, draw_stock_shadow_vectors);
    active_stock_vectors = 0;
    return result;
}

int xpp_vectors_begin_page(struct x70_vectors *vectors, unsigned int page)
{
    unsigned int texture = 0;
    int previous = 0;
    unsigned int format, type;

    if (!vectors || page >= vectors->page_limit ||
        page >= X70_VECTORS_PAGES)
        return -1;
    if (vectors->textures[page]) return 0;
    format = vectors->format == X70_VECTORS_ALPHA8 ? XPP_GL_ALPHA : XPP_GL_RGBA;
    type = vectors->format == X70_VECTORS_RGBA4 ? XPP_GL_UNSIGNED_SHORT_4_4_4_4 :
        XPP_GL_UNSIGNED_BYTE;
    gles_get_integer(XPP_GL_TEXTURE_BINDING_2D, &previous);
    if (gles_get_current_error()) return -1;
    gles_gen_textures(1, &texture);
    if (!texture) return -1;
    gles_bind_texture(XPP_GL_TEXTURE_2D, texture);
    gles_tex_parameter_integer_scalar(XPP_GL_TEXTURE_2D, XPP_GL_TEXTURE_MIN_FILTER,
                                      XPP_GL_LINEAR);
    gles_tex_parameter_integer_scalar(XPP_GL_TEXTURE_2D, XPP_GL_TEXTURE_MAG_FILTER,
                                      XPP_GL_LINEAR);
    gles_tex_parameter_integer_scalar(XPP_GL_TEXTURE_2D, XPP_GL_TEXTURE_WRAP_S,
                                      XPP_GL_CLAMP_TO_EDGE);
    gles_tex_parameter_integer_scalar(XPP_GL_TEXTURE_2D, XPP_GL_TEXTURE_WRAP_T,
                                      XPP_GL_CLAMP_TO_EDGE);
    gles_tex_image2d(XPP_GL_TEXTURE_2D, 0, (int)format,
        (int)vectors->page_size, (int)vectors->page_size, 0, format,
        type, 0);
    unsigned int error = gles_get_current_error();
    gles_bind_texture(XPP_GL_TEXTURE_2D, (unsigned int)previous);
    if (gles_get_current_error()) error = 1;
    if (error) {
        gles_delete_textures(1, &texture);
        (void)gles_get_current_error();
        return -1;
    }
    vectors->textures[page] = texture;
    return 0;
}

int xpp_vectors_upload_alpha(struct x70_vectors *vectors,
                             const struct x70_vector *entry,
                             const unsigned char *pixels,
                             unsigned int width, unsigned int height)
{
    static unsigned char rgba_row[X70_VECTORS_ARTWORK_PAGE * 4u] GVFF_SCRATCH(rgba_row);
    unsigned int format;
    int texture = 0, alignment = 4;

    if (!vectors || !entry || !pixels || entry->page >= X70_VECTORS_PAGES ||
        width != (unsigned int)entry->w + 2u ||
        height != (unsigned int)entry->h + 2u || width > vectors->page_size ||
        height > vectors->page_size || entry->x == 0 || entry->y == 0 ||
        entry->x + entry->w >= vectors->page_size ||
        entry->y + entry->h >= vectors->page_size ||
        xpp_vectors_begin_page(vectors, entry->page)) return -1;

    format = vectors->format == X70_VECTORS_ALPHA8 ? XPP_GL_ALPHA : XPP_GL_RGBA;
    gles_get_integer(XPP_GL_TEXTURE_BINDING_2D, &texture);
    if (gles_get_current_error()) return -1;
    gles_get_integer(XPP_GL_UNPACK_ALIGNMENT, &alignment);
    if (gles_get_current_error()) return -1;
    gles_bind_texture(XPP_GL_TEXTURE_2D, vectors->textures[entry->page]);
    gles_pixel_store(XPP_GL_UNPACK_ALIGNMENT, 1);
    if (vectors->format == X70_VECTORS_ALPHA8) {
        gles_tex_sub_image2d(XPP_GL_TEXTURE_2D, 0, (int)entry->x - 1,
            (int)entry->y - 1, (int)width, (int)height, format,
            XPP_GL_UNSIGNED_BYTE, pixels);
    } else {
        for (unsigned int y = 0; y < height; ++y) {
            for (unsigned int x = 0; x < width; ++x) {
                unsigned int offset = x * 4u;
                rgba_row[offset] = rgba_row[offset + 1u] =
                    rgba_row[offset + 2u] = 255;
                rgba_row[offset + 3u] = pixels[y * width + x];
            }
            gles_tex_sub_image2d(XPP_GL_TEXTURE_2D, 0,
                (int)entry->x - 1, (int)entry->y - 1 + (int)y,
                (int)width, 1, format, XPP_GL_UNSIGNED_BYTE, rgba_row);
        }
    }
    unsigned int error = gles_get_current_error();
    gles_pixel_store(XPP_GL_UNPACK_ALIGNMENT, (unsigned int)alignment);
    gles_bind_texture(XPP_GL_TEXTURE_2D, (unsigned int)texture);
    if (gles_get_current_error()) error = 1;
    return error ? -1 : 0;
}

int xpp_vectors_upload_alpha_row(struct x70_vectors *vectors,
                                 const struct x70_vector *entry,
                                 const unsigned char *pixels,
                                 unsigned int width, unsigned int row)
{
    int texture = 0, alignment = 4;
    if (!vectors || !entry || !pixels || vectors->format != X70_VECTORS_ALPHA8 ||
        entry->page >= X70_VECTORS_PAGES || width != (unsigned int)entry->w + 2u ||
        row >= (unsigned int)entry->h + 2u || width > vectors->page_size ||
        entry->x == 0 || entry->y == 0 || entry->x + entry->w >= vectors->page_size ||
        entry->y + entry->h >= vectors->page_size ||
        xpp_vectors_begin_page(vectors, entry->page)) return -1;
    gles_get_integer(XPP_GL_TEXTURE_BINDING_2D, &texture);
    if (gles_get_current_error()) return -1;
    gles_get_integer(XPP_GL_UNPACK_ALIGNMENT, &alignment);
    if (gles_get_current_error()) return -1;
    gles_bind_texture(XPP_GL_TEXTURE_2D, vectors->textures[entry->page]);
    gles_pixel_store(XPP_GL_UNPACK_ALIGNMENT, 1);
    gles_tex_sub_image2d(XPP_GL_TEXTURE_2D, 0, (int)entry->x - 1,
        (int)entry->y - 1 + (int)row, (int)width, 1, XPP_GL_ALPHA,
        XPP_GL_UNSIGNED_BYTE, pixels);
    unsigned int error = gles_get_current_error();
    gles_pixel_store(XPP_GL_UNPACK_ALIGNMENT, (unsigned int)alignment);
    gles_bind_texture(XPP_GL_TEXTURE_2D, (unsigned int)texture);
    if (gles_get_current_error()) error = 1;
    return error ? -1 : 0;
}

int xpp_vectors_upload_rgba_row(struct x70_vectors *vectors,
                                const struct x70_vector *entry,
                                const unsigned char *pixels,
                                unsigned int width, unsigned int row)
{
    int texture = 0, alignment = 4;
    if (!vectors || !entry || !pixels ||
        (vectors->format != X70_VECTORS_RGBA4 && vectors->format != X70_VECTORS_RGBA8 &&
         vectors->format != X70_VECTORS_ALPHA8) ||
        entry->page >= X70_VECTORS_PAGES || width != (unsigned int)entry->w + 2u ||
        row >= (unsigned int)entry->h + 2u || width > vectors->page_size ||
        entry->x == 0 || entry->y == 0 || entry->x + entry->w >= vectors->page_size ||
        entry->y + entry->h >= vectors->page_size ||
        xpp_vectors_begin_page(vectors, entry->page)) return -1;
    gles_get_integer(XPP_GL_TEXTURE_BINDING_2D, &texture);
    if (gles_get_current_error()) return -1;
    gles_get_integer(XPP_GL_UNPACK_ALIGNMENT, &alignment);
    if (gles_get_current_error()) return -1;
    gles_bind_texture(XPP_GL_TEXTURE_2D, vectors->textures[entry->page]);
    gles_pixel_store(XPP_GL_UNPACK_ALIGNMENT, 1);
    const void *upload = pixels;
    unsigned int type = XPP_GL_UNSIGNED_BYTE, format = XPP_GL_RGBA;
    if (vectors->format == X70_VECTORS_ALPHA8) {
        /* A tinted (mask) cache keeps coverage alone: the image colour
         * supplies the rest when it is drawn. */
        unsigned char *alpha = (unsigned char *)FM_vectors_rgba4_upload_row;
        for (unsigned int x = 0; x < width; ++x) alpha[x] = pixels[x * 4u + 3u];
        upload = alpha;
        format = XPP_GL_ALPHA;
    } else if (vectors->format == X70_VECTORS_RGBA4) {
        type = XPP_GL_UNSIGNED_SHORT_4_4_4_4;
        for (unsigned int x = 0; x < width; ++x) {
            unsigned int offset = x * 4u;
            FM_vectors_rgba4_upload_row[x] = (unsigned short)(
                ((unsigned int)(pixels[offset] >> 4) << 12) |
                ((unsigned int)(pixels[offset + 1u] >> 4) << 8) |
                ((unsigned int)(pixels[offset + 2u] >> 4) << 4) |
                (pixels[offset + 3u] >> 4));
        }
        upload = FM_vectors_rgba4_upload_row;
    }
    gles_tex_sub_image2d(XPP_GL_TEXTURE_2D, 0, (int)entry->x - 1,
        (int)entry->y - 1 + (int)row, (int)width, 1, format, type, upload);
    unsigned int error = gles_get_current_error();
    gles_pixel_store(XPP_GL_UNPACK_ALIGNMENT, (unsigned int)alignment);
    gles_bind_texture(XPP_GL_TEXTURE_2D, (unsigned int)texture);
    if (gles_get_current_error()) error = 1;
    return error ? -1 : 0;
}

static float gvff_exp_negative(float value)
{
    if (value >= 16.0f) return 0.0f;
    float reduced = value * (1.0f / 16.0f);
    float term = 1.0f, result = 1.0f;
    for (unsigned int i = 1; i <= 14u; ++i) {
        term *= -reduced / (float)i;
        result += term;
    }
    for (unsigned int i = 0; i < 4u; ++i) result *= result;
    return result > 0.0f ? result : 0.0f;
}

/* Raster an alpha source into the padded, half-resolution shadow cell. The
 * horizontal rows are retained in a bounded ring, so large shadows do not
 * need a second full-size image buffer. */
int xpp_vectors_render_shadow_rows(struct x70_vectors *vectors,
                                   const struct x70_vector *entry,
                                   unsigned int source_width,
                                   unsigned int source_height, float radius,
                                   xpp_vectors_shadow_row_fn read_alpha,
                                   void *context)
{
    float weights[GVFF_SHADOW_KERNEL_SIZE];
    unsigned int full_pad, pad, ring_rows, next_source = 0;
    float sigma, total = 0.0f;
    unsigned char *ring;
    if (!vectors || !entry || !read_alpha || !(radius > 0.0f) ||
        !entry->w || !entry->h || entry->w + 2u > GVFF_MAX_PIXELS ||
        entry->h + 2u > GVFF_MAX_PIXELS) return -1;
    full_pad = x70_vectors_shadow_padding(entry->id);
    pad = (full_pad + 1u) / 2u;
    if (!pad || pad > GVFF_MAX_SHADOW_PAD || entry->w <= 2u * pad ||
        entry->h <= 2u * pad || source_width != entry->w - 2u * pad ||
        source_height != entry->h - 2u * pad) return -1;
    ring_rows = 2u * pad + 1u;
    ring = malloc(ring_rows * (unsigned int)entry->w);
    if (!ring) return -1;
    sigma = radius * 0.5f;
    for (int offset = -(int)pad; offset <= (int)pad; ++offset) {
        float normalized = (float)offset / sigma;
        float weight = gvff_exp_negative(0.5f * normalized * normalized);
        weights[offset + (int)pad] = weight;
        total += weight;
    }
    if (!(total > 0.0f)) {
        free(ring);
        return -1;
    }
    for (unsigned int i = 0; i < ring_rows; ++i) weights[i] /= total;

    for (unsigned int row = 0; row < (unsigned int)entry->h + 2u; ++row) {
        memset(FM_vectors_upload_row, 0, ((unsigned int)entry->w + 2u) * 4u);
        memset(gvff_shadow_alpha, 0, (unsigned int)entry->w + 2u);
        if (row && row <= entry->h) {
            unsigned int output_y = row - 1u;
            unsigned int last_source = output_y + pad;
            if (last_source >= entry->h) last_source = entry->h - 1u;
            while (next_source <= last_source) {
                unsigned int source_y = next_source >= pad ? next_source - pad : source_height;
                unsigned char *horizontal = ring +
                    (next_source % ring_rows) * (unsigned int)entry->w;
                memset(horizontal, 0, entry->w);
                if (source_y < source_height) {
                    if (read_alpha(context, source_y, gvff_shadow_alpha)) {
                        free(ring);
                        return -1;
                    }
                    for (unsigned int x = 0; x < entry->w; ++x) {
                        float coverage = 0.0f;
                        for (int offset = -(int)pad; offset <= (int)pad; ++offset) {
                            int source_x = (int)x - offset - (int)pad;
                            if (source_x >= 0 && source_x < (int)source_width)
                                coverage += gvff_shadow_alpha[source_x] *
                                    weights[offset + (int)pad];
                        }
                        horizontal[x] = (unsigned char)(coverage > 255.0f ? 255.0f :
                            coverage + 0.5f);
                    }
                }
                ++next_source;
            }
            memset(gvff_shadow_alpha, 0, (unsigned int)entry->w + 2u);
            for (unsigned int x = 0; x < entry->w; ++x) {
                float coverage = 0.0f;
                for (int offset = -(int)pad; offset <= (int)pad; ++offset) {
                    int source_y = (int)output_y - offset;
                    if (source_y >= 0 && source_y < (int)entry->h)
                        coverage += ring[((unsigned int)source_y % ring_rows) *
                            (unsigned int)entry->w + x] *
                            weights[offset + (int)pad];
                }
                unsigned int pixel = (x + 1u) * 4u;
                unsigned char alpha = (unsigned char)(coverage > 255.0f ? 255.0f :
                    coverage + 0.5f);
                if (vectors->format == X70_VECTORS_ALPHA8)
                    gvff_shadow_alpha[x + 1u] = alpha;
                else {
                    FM_vectors_upload_row[pixel] = FM_vectors_upload_row[pixel + 1u] =
                        FM_vectors_upload_row[pixel + 2u] = 255u;
                    FM_vectors_upload_row[pixel + 3u] = alpha;
                }
            }
        }
        int upload_error = vectors->format == X70_VECTORS_ALPHA8 ?
            xpp_vectors_upload_alpha_row(vectors, entry, gvff_shadow_alpha,
                (unsigned int)entry->w + 2u, row) :
            xpp_vectors_upload_rgba_row(vectors, entry, FM_vectors_upload_row,
                (unsigned int)entry->w + 2u, row);
        if (upload_error) {
            free(ring);
            return -1;
        }
    }
    free(ring);
    return 0;
}

int x70_vectors_render_with(struct x70_vectors *vectors,
                            const struct x70_vector *entries,
                            unsigned int count, x70_vectors_draw_fn draw)
{
    if (!vectors || !entries || !count || !draw) return -1;
    for (unsigned int page = 0; page < X70_VECTORS_PAGES; ++page) {
        int present = 0;
        for (unsigned int i = 0; i < count; ++i)
            if (entries[i].page == page) { present = 1; break; }
        if (!present) continue;
        if (xpp_vectors_begin_page(vectors, page) || draw(entries, count, page))
            return -1;
    }
    return 0;
}

void x70_vectors_render_destroy(struct x70_vectors *vectors)
{
    unsigned int pages[X70_VECTORS_PAGES];
    unsigned int count = 0;
    int previous = 0;
    if (!vectors) return;
    for (unsigned int i = 0; i < X70_VECTORS_PAGES; ++i) {
        if (vectors->textures[i]) pages[count++] = vectors->textures[i];
    }
    if (!count) return;
    gles_get_integer(XPP_GL_TEXTURE_BINDING_2D, &previous);
    if (gles_get_current_error()) return;
    gles_delete_textures((int)count, pages);
    (void)gles_get_current_error();
    for (unsigned int i = 0; i < X70_VECTORS_PAGES; ++i) vectors->textures[i] = 0;
    gles_bind_texture(XPP_GL_TEXTURE_2D, (unsigned int)previous);
    (void)gles_get_current_error();
}
