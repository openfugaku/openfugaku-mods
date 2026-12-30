#include "focal_layer_gl.h"
#include "focal_corner_mask.h"
#include "quad.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

_Static_assert(FOCAL_LAYER_GL_RADIUS <= FOCAL_CORNER_MASK_RADIUS, "atlas corners fit the corner mask");

/* The layer being drawn: its maps, and whether its opaque cover is recorded. */
struct layer_state {
    const struct Focal_Layer *layer;
    unsigned int nesting;
    struct Focal_LayerMap content, frame;
    float opacity; /* composed, before a blur group's scale: its children's parent opacity */
    int covered;
};

/* Clip nesting: masked layers and CLIP_PUSH items share one stack. */
enum { CLIP_DEPTH = 8 };

struct filter_scope {
    const struct Focal_LayerGLFilter *filter;
    const void *state;
    const struct filter_scope *parent;
};

struct builder {
    struct Focal_LayerGL *batch;
    const struct Focal_LayerTree *tree;
    const struct x70_glyphs *glyphs;
    const struct x70_vector_atlases *vectors;
    /* The map of the item being drawn: its layer's frame map for
     * FOCAL_DL_IN_FRAME items, else its content map. */
    const struct Focal_LayerMap *map;
    struct Focal_LayerMap native; /* native_box's map */
    /* Layout pixels to native viewport physical pixels: 1.0 when unscaled. */
    float view_scale_x, view_scale_y;
    short clips[CLIP_DEPTH + 1][4];
    /* Each pushed clip's own right edge, before intersecting the outer ones:
     * a fitting text is checked against the clip it is laid out in. */
    short clip_right[CLIP_DEPTH + 1];
    unsigned int depth;
    const struct filter_scope *filters;
    const struct filter_scope *splitter;
    float opacity_scale; /* remove the enclosing blur group's composite opacity */
    int active_span;
    uint16_t layer; /* the layer whose items are drawn */
};

/* A box in its layer's coordinates, from an item's 1/8 pixel fields. */
struct item_box {
    float x, y, width, height;
};

static const struct Focal_LayerMap identity = {
    1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0,
};

/* Out of line: every box rounds in a dozen places. */
static __attribute__((noinline)) int rounded(float value)
{
    return (int)(value >= 0 ? value + 0.5f : value - 0.5f);
}

static int minimum(int a, int b) { return a < b ? a : b; }
static int maximum(int a, int b) { return a > b ? a : b; }
static int absolute(int value) { return value < 0 ? -value : value; }

/* An unscaled layer translates before rounding, so its commands land where a
 * fresh layout at the translated position would put them. A scaled layer
 * maps the rounded corners in append_quad. */
static int command_coordinate(const struct builder *builder, float value,
                              int vertical)
{
    if (builder->map->scale_x == 1.0f && builder->map->scale_y == 1.0f)
        value += vertical ? builder->map->y : builder->map->x;
    return rounded(value);
}

static int screen_coordinate(const struct builder *builder, float value,
                             int vertical)
{
    return rounded((vertical ? builder->map->scale_y :
                               builder->map->scale_x) * value +
                   (vertical ? builder->map->y : builder->map->x));
}

/* In a native viewport a square box lands on the output's pixels: its corners
 * round once, after mapping. Rounding to a layout pixel first moves an edge
 * by up to a pixel and stretches artwork past the cell drawn for it. The item
 * then draws with a map that leaves those corners in place. */
static void native_box(struct builder *builder, struct item_box *box)
{
    const int x = screen_coordinate(builder, box->x, 0);
    const int y = screen_coordinate(builder, box->y, 1);
    box->width = (float)(screen_coordinate(builder, box->x + box->width, 0) - x);
    box->height = (float)(screen_coordinate(builder, box->y + box->height, 1) - y);
    box->x = (float)x;
    box->y = (float)y;
    builder->native = identity;
    builder->native.opacity = builder->map->opacity;
    builder->native.dim = builder->map->dim;
    /* A mirrored layer (Focal_reflectLayer) maps the right edge left of the left one. The box keeps a
     * positive size, as every painter expects, and the map mirrors it in place. */
    if (box->width < 0.0f) {
        box->x += box->width;
        box->width = -box->width;
        builder->native.scale_x = -1.0f;
        builder->native.x = 2.0f * box->x + box->width;
    }
    if (box->height < 0.0f) {
        box->y += box->height;
        box->height = -box->height;
        builder->native.scale_y = -1.0f;
        builder->native.y = 2.0f * box->y + box->height;
    }
    builder->map = &builder->native;
}

/* The first frame rectangle of an opaque layer at full opacity covers the
 * quads before it, clipped as its own quads are. */
static void record_cover(struct builder *builder, const struct item_box *box)
{
    struct Focal_LayerGL *batch = builder->batch;
    const short *clip = builder->clips[builder->depth];
    struct Focal_LayerGLCover *cover;
    int x0, y0, x1, y1;
    if (batch->cover_count >= FOCAL_LAYER_GL_LAYER_COVERS) return;
    /* Round the corners as the element's own quads round them. */
    x0 = command_coordinate(builder, box->x, 0);
    y0 = command_coordinate(builder, box->y, 1);
    x1 = command_coordinate(builder, box->x + box->width, 0);
    y1 = command_coordinate(builder, box->y + box->height, 1);
    if (builder->map->scale_x != 1.0f || builder->map->scale_y != 1.0f) {
        x0 = screen_coordinate(builder, (float)x0, 0);
        y0 = screen_coordinate(builder, (float)y0, 1);
        x1 = screen_coordinate(builder, (float)x1, 0);
        y1 = screen_coordinate(builder, (float)y1, 1);
    }
    if (x1 < x0) { int swap = x0; x0 = x1; x1 = swap; }
    if (y1 < y0) { int swap = y0; y0 = y1; y1 = swap; }
    const struct FM_Rect bounds = FM_Rect_intersect((struct FM_Rect){x0, y0, x1, y1},
                                                    FM_Rect_fromBox(clip));
    if (FM_Rect_empty(bounds)) return;
    cover = &batch->covers[batch->cover_count++];
    FM_Rect_toBox(cover->bounds, bounds);
    cover->quad = (unsigned short)batch->quads;
}

/* A clip change invalidates the active span. The common append only
 * needs to compare the texture. */
static __attribute__((noinline)) struct Focal_LayerGLSpan *start_span(
    struct builder *builder, unsigned int texture)
{
    struct Focal_LayerGL *batch = builder->batch;
    if (batch->span_count >= FOCAL_LAYER_GL_SPANS) return 0;
    builder->active_span = (int)batch->span_count++;
    struct Focal_LayerGLSpan *span = &batch->spans[builder->active_span];
    span->first = (unsigned short)batch->quads;
    span->count = 0;
    span->texture = (unsigned short)texture;
    for (unsigned int i = 0; i < 4; ++i) span->clip[i] = builder->clips[builder->depth][i];
    return span;
}

/* The next quad's four vertices in the active span, or NULL when full. */
static inline struct Focal_LayerGLVertex *next_quad(struct builder *builder, unsigned int texture)
{
    struct Focal_LayerGL *batch = builder->batch;
    if (batch->quads == FOCAL_LAYER_GL_QUADS) return 0;
    struct Focal_LayerGLSpan *span = builder->active_span >= 0 ?
        &batch->spans[builder->active_span] : 0;
    if (!span || span->texture != texture) {
        span = start_span(builder, texture);
        if (!span) return 0;
    }
    ++span->count;
    return &batch->vertices[batch->quads++ * 4];
}

static void mark_shaded_span(struct builder *builder)
{
    const unsigned int span = (unsigned int)builder->active_span;
    builder->batch->shaded_spans[span / 32u] |= 1u << (span % 32u);
}

struct quad_split {
    struct builder *builder;
    unsigned int texture;
};

static int emit_split_quad(void *context, const struct Focal_LayerGLVertex corners[4])
{
    const struct quad_split *split = context;
    struct Focal_LayerGLVertex *vertices = next_quad(split->builder, split->texture);
    if (!vertices) return -1;
    /* One copy per quad: a per-vertex struct copy is a call each on the camera. */
    memcpy(vertices, corners, 4 * sizeof *corners);
    return 0;
}

/* The quad corners are in screen pixels and the paint includes layer alpha. */
static int append_mapped_quad(struct builder *builder,
                              int x0, int y0, int x1, int y1,
                              int u0, int v0, int u1, int v1,
                              uint32_t rgba, uint32_t to, int across,
                              unsigned int texture)
{
    struct Focal_LayerGLVertex split_vertices[4], *vertices = split_vertices;
    if (!((rgba | to) >> 24)) return 0;
    /* Retained navigation pages and lazy rows may lie wholly outside the
     * current scissor. Reject them before consuming a quad or texture span. */
    const short *clip = builder->clips[builder->depth];
    if (clip[2] <= clip[0] || clip[3] <= clip[1] || x0 == x1 || y0 == y1 ||
        maximum(x0, x1) <= clip[0] || minimum(x0, x1) >= clip[2] ||
        maximum(y0, y1) <= clip[1] || minimum(y0, y1) >= clip[3]) return 0;
    const struct filter_scope *splitter = builder->splitter;
    if (splitter) {
        /* Splitters take corners in screen order. Keep the texture and
         * paint endpoints with their positions when a layer is mirrored. */
        if (x1 < x0) {
            int swap = x0; x0 = x1; x1 = swap;
            swap = u0; u0 = u1; u1 = swap;
            if (across) { uint32_t paint = rgba; rgba = to; to = paint; }
        }
        if (y1 < y0) {
            int swap = y0; y0 = y1; y1 = swap;
            swap = v0; v0 = v1; v1 = swap;
            if (!across) { uint32_t paint = rgba; rgba = to; to = paint; }
        }
    } else {
        vertices = next_quad(builder, texture);
        if (!vertices) return -1;
    }
    store_quad(vertices, x0, y0, x1, y1, u0, v0, u1, v1, rgba, to, across);
    if (!splitter) return 0;
    struct quad_split split = {.builder = builder, .texture = texture};
    const unsigned int first = builder->batch->quads;
    const int result = splitter->filter->split_quad(splitter->state, vertices, clip, across,
                                                    emit_split_quad, &split);
    if (builder->batch->quads != first) mark_shaded_span(builder);
    return result;
}

/* A paint darkened by a layer map's dim, each color rounded to nearest and
 * alpha untouched. Black at opacity `dim` over the paint gives the same
 * color, so a dimmed layer needs no layer above it. */
static __attribute__((noinline)) uint32_t dimmed(uint32_t rgba, unsigned int dim)
{
    uint32_t paint = rgba & 0xff000000u;
    for (unsigned int shift = 0; dim && shift < 24u; shift += 8u)
        paint |= ((((rgba >> shift) & 0xffu) * (255u - dim) + 127u) / 255u) << shift;
    return dim ? paint : rgba;
}

/* A quad shaded between two paints along its horizontal or vertical axis. */
static int append_shaded_quad(struct builder *builder,
                              int x0, int y0, int x1, int y1,
                              int u0, int v0, int u1, int v1,
                              uint32_t rgba, uint32_t to, int across,
                              unsigned int texture)
{
    if (x1 <= x0 || y1 <= y0) return 0;
    const struct Focal_LayerMap *map = builder->map;
    const unsigned int from_alpha = maximum(0, minimum(255, rounded((float)(rgba >> 24) * map->opacity)));
    const unsigned int to_alpha = maximum(0, minimum(255, rounded((float)(to >> 24) * map->opacity)));
    if (!(from_alpha | to_alpha)) return 0;
    rgba = dimmed(rgba, map->dim);
    to = dimmed(to, map->dim);
    if (map->scale_x != 1.0f || map->scale_y != 1.0f) {
        x0 = screen_coordinate(builder, (float)x0, 0);
        y0 = screen_coordinate(builder, (float)y0, 1);
        x1 = screen_coordinate(builder, (float)x1, 0);
        y1 = screen_coordinate(builder, (float)y1, 1);
    }
    return append_mapped_quad(builder, x0, y0, x1, y1, u0, v0, u1, v1,
                              (rgba & 0xffffffu) | (from_alpha << 24),
                              (to & 0xffffffu) | (to_alpha << 24), across, texture);
}

static int append_quad(struct builder *builder,
                       int x0, int y0, int x1, int y1,
                       int u0, int v0, int u1, int v1,
                       uint32_t rgba, unsigned int texture)
{
    return append_shaded_quad(builder, x0, y0, x1, y1, u0, v0, u1, v1, rgba, rgba, 0,
                              texture);
}

enum { SHAPE_KIND_CIRCLE = 0, SHAPE_KIND_SHADOW = 1, SHAPE_KIND_CONTINUOUS = 2, SHAPE_KIND_HAIRLINE = 3 };

/* Falloff profile of a shadow, integer and exact: a smoothstep from 0 at the
 * outer edge to 255 at `falloff` texels in, scaled by falloff^3. */
static unsigned int shadow_profile(unsigned int i, unsigned int falloff)
{
    unsigned int cube;
    if (i >= falloff) return 255u;
    cube = falloff * falloff * falloff;
    return (255u * (3u * i * i * falloff - 2u * i * i * i) + cube / 2u) / cube;
}

/* Shadow tiles are (falloff + 2) texels square. Texels 0..falloff-1 hold the
 * falloff of each corner and edge, and columns or rows falloff and falloff + 1
 * are the plateau, so edge quads may sample across one texel without leaving it. */
static void raster_shadow(struct Focal_LayerGL *batch, unsigned int falloff,
                          unsigned int x, unsigned int y)
{
    unsigned int size = falloff + 2u, i, j;
    for (j = 0; j < size; ++j) {
        unsigned int row = shadow_profile(j, falloff);
        for (i = 0; i < size; ++i) {
            unsigned int column = shadow_profile(i, falloff);
            batch->atlas[(y + j) * FOCAL_LAYER_GL_ATLAS + x + i] =
                (unsigned char)((row * column + 127u) / 255u);
        }
    }
}

/* Reserve a square cell of `size` texels in the atlas, shelf by shelf. */
static int allocate_cell(struct Focal_LayerGL *batch, unsigned int size,
                         unsigned int *cell_x, unsigned int *cell_y)
{
    unsigned int x = batch->shelf_x, y = batch->shelf_y;
    unsigned int shelf_height = batch->shelf_height;
    if (x + size > FOCAL_LAYER_GL_ATLAS) {
        x = 0;
        y += shelf_height;
        shelf_height = 0;
    }
    if (batch->shape_count >= FOCAL_LAYER_GL_SHAPES || y + size > FOCAL_LAYER_GL_ATLAS) {
        batch->shape_atlas_full = 1;
        return -1;
    }
    batch->shelf_x = x + size;
    batch->shelf_y = y;
    batch->shelf_height = maximum((int)shelf_height, (int)size);
    *cell_x = x;
    *cell_y = y;
    return 0;
}

/* The atlas cell of a shape, rasterized on first use. */
static int shape_cell(struct Focal_LayerGL *batch, unsigned int kind,
                      unsigned int size, unsigned int width,
                      unsigned int *tile_x, unsigned int *tile_y)
{
    unsigned int i, x, y;
    for (i = 0; i < batch->shape_count; ++i) {
        if (batch->shapes[i].kind == kind && batch->shapes[i].radius == size &&
            batch->shapes[i].width == width) {
            *tile_x = batch->shapes[i].x;
            *tile_y = batch->shapes[i].y;
            return 0;
        }
    }
    if (!size || size > FOCAL_LAYER_GL_RADIUS || allocate_cell(batch, size + 2u, &x, &y)) return -1;
    ++x; ++y;
    batch->shapes[batch->shape_count].radius = (unsigned char)size;
    batch->shapes[batch->shape_count].width = (unsigned char)width;
    batch->shapes[batch->shape_count].x = x;
    batch->shapes[batch->shape_count].y = y;
    batch->shapes[batch->shape_count].kind = (unsigned char)kind;
    ++batch->shape_count;
    if (kind == SHAPE_KIND_HAIRLINE) {
        for (unsigned int row = 0; row < size; ++row)
            for (unsigned int col = 0; col < size; ++col)
                batch->atlas[(y + row) * FOCAL_LAYER_GL_ATLAS + x + col] = (!row || !col) ? 255 : 0;
    } else if (kind == SHAPE_KIND_SHADOW) raster_shadow(batch, width, x, y);
    else if (kind == SHAPE_KIND_CONTINUOUS)
        Focal_CornerMask_drawContinuous(size, width, &batch->atlas[y * FOCAL_LAYER_GL_ATLAS + x],
                                        FOCAL_LAYER_GL_ATLAS);
    else Focal_CornerMask_drawCircle(size, width, &batch->atlas[y * FOCAL_LAYER_GL_ATLAS + x],
                                     FOCAL_LAYER_GL_ATLAS);
    /* Linear sampling must never reach a neighboring cell as shadows
     * enlarge or a parent scales. Extend each edge through a one-texel gutter. */
    for (unsigned int row = 0; row < size + 2u; ++row) {
        unsigned int source_y = y + (row ? row > size ? size - 1u : row - 1u : 0);
        for (unsigned int column = 0; column < size + 2u; ++column) {
            unsigned int source_x = x + (column ? column > size ? size - 1u : column - 1u : 0);
            batch->atlas[(y - 1u + row) * FOCAL_LAYER_GL_ATLAS + x - 1u + column] =
                batch->atlas[source_y * FOCAL_LAYER_GL_ATLAS + source_x];
        }
    }
    *tile_x = x;
    *tile_y = y;
    return 0;
}

static unsigned int clamped_radius(float value, int width, int height)
{
    int max_radius = minimum(width, height) / 2;
    int radius;
    if (value <= 0 || max_radius <= 0) return 0;
    radius = rounded(value);
    return (unsigned int)minimum(radius, max_radius);
}

/* Corners may meet at the middle of a short side; their cells stay at most
 * 64 texels, with linear sampling when the screen footprint is larger. */
static unsigned int corner_extent(unsigned int radius, unsigned int requested,
                                  int width, int height, int *circle)
{
    int half = minimum(width, height) / 2;
    unsigned int extent;
    *circle = requested * 2u >= (unsigned int)minimum(width, height);
    if (*circle) return radius;
    extent = (radius * 152866u + 50000u) / 100000u;
    return (unsigned int)minimum((int)extent, half);
}

static int corner_quad(struct builder *builder, unsigned int corner,
                       int x0, int y0, int x1, int y1,
                       unsigned int radius, unsigned int width, int circle, uint32_t rgba, int hairline)
{
    unsigned int tile_x, tile_y, size, cell_width;
    int right = (corner & 1) != 0;
    int bottom = (corner & 2) != 0;
    int r = (int)radius;
    if (!radius) return 0;
    size = (unsigned int)minimum((int)radius * maximum(1, builder->batch->raster_density),
                                 FOCAL_LAYER_GL_RADIUS);
    cell_width = width ? maximum(1, (int)((width * size + radius / 2u) / radius)) : 0;
    if (hairline && width) cell_width = 1;
    if (cell_width > size) cell_width = size;
    if (shape_cell(builder->batch, circle ? SHAPE_KIND_CIRCLE : SHAPE_KIND_CONTINUOUS,
                   size, cell_width, &tile_x, &tile_y)) return -1;
    return append_quad(builder,
        right ? x1 - r : x0,
        bottom ? y1 - r : y0,
        right ? x1 : x0 + r,
        bottom ? y1 : y0 + r,
        right ? (int)tile_x + (int)size : (int)tile_x,
        bottom ? (int)tile_y + (int)size : (int)tile_y,
        right ? (int)tile_x : (int)tile_x + (int)size,
        bottom ? (int)tile_y : (int)tile_y + (int)size,
        rgba, 0);
}

static int rounded_box(struct builder *builder,
                       int x0, int y0, int x1, int y1,
                       const unsigned int radius[4], const int circle[4], uint32_t rgba)
{
    int points[6], count = 0, i, j;
    for (i = 0; i < 4; ++i) {
        if (corner_quad(builder, (unsigned int)i, x0, y0, x1, y1,
                        radius[i], 0, circle[i], rgba, 0)) return -1;
    }
    points[count++] = y0;
    points[count++] = y0 + (int)radius[0];
    points[count++] = y0 + (int)radius[1];
    points[count++] = y1 - (int)radius[2];
    points[count++] = y1 - (int)radius[3];
    points[count++] = y1;
    for (i = 1; i < count; ++i) {
        int value = points[i];
        for (j = i; j > 0 && points[j - 1] > value; --j) points[j] = points[j - 1];
        points[j] = value;
    }
    for (i = 0; i + 1 < count; ++i) {
        int top = points[i], bottom = points[i + 1], left = 0, right = 0;
        if (bottom <= top) continue;
        if (top < y0 + (int)radius[0]) left = (int)radius[0];
        else if (top >= y1 - (int)radius[2]) left = (int)radius[2];
        if (top < y0 + (int)radius[1]) right = (int)radius[1];
        else if (top >= y1 - (int)radius[3]) right = (int)radius[3];
        if (append_quad(builder, x0 + left, top, x1 - right, bottom,
                        1, 1, 1, 1, rgba, 0)) return -1;
    }
    return 0;
}

static int solid_box(struct builder *builder, int x0, int y0,
                     int x1, int y1, uint32_t rgba)
{
    return append_quad(builder, x0, y0, x1, y1, 1, 1, 1, 1, rgba, 0);
}

/* RECT: corner radii are one byte each in arg, top-left lowest. */
static int draw_rectangle(struct builder *builder, const struct item_box *box,
                          const struct Focal_DLItem *item)
{
    int x0 = command_coordinate(builder, box->x, 0);
    int y0 = command_coordinate(builder, box->y, 1);
    int x1 = command_coordinate(builder, box->x + box->width, 0);
    int y1 = command_coordinate(builder, box->y + box->height, 1);
    unsigned int radius[4];
    int circle[4], i;
    int width = x1 - x0, height = y1 - y0;
    if (width <= 0 || height <= 0) return 0;
    radius[0] = item->arg & 0xffu;
    radius[1] = (item->arg >> 8) & 0xffu;
    radius[2] = (item->arg >> 16) & 0xffu;
    radius[3] = item->arg >> 24;
    if (!radius[0] && !radius[1] && !radius[2] && !radius[3])
        return solid_box(builder, x0, y0, x1, y1, item->rgba);
    for (i = 0; i < 4; ++i) {
        unsigned int requested = radius[i];
        radius[i] = corner_extent(clamped_radius((float)requested, width, height),
                                  requested, width, height, &circle[i]);
    }
    return rounded_box(builder, x0, y0, x1, y1, radius, circle, item->rgba);
}

/* GRADIENT: square, `rgba` at the top edge shading to `arg` at the bottom, or
 * left to right with FOCAL_DL_GRADIENT_ACROSS. */
static int draw_gradient(struct builder *builder, const struct item_box *box,
                         const struct Focal_DLItem *item)
{
    int x0 = command_coordinate(builder, box->x, 0);
    int y0 = command_coordinate(builder, box->y, 1);
    int x1 = command_coordinate(builder, box->x + box->width, 0);
    int y1 = command_coordinate(builder, box->y + box->height, 1);
    const unsigned int first = builder->batch->quads;
    int result = append_shaded_quad(builder, x0, y0, x1, y1, 1, 1, 1, 1, item->rgba, item->arg,
                                    item->c & FOCAL_DL_GRADIENT_ACROSS, 0);
    if (!builder->splitter && builder->batch->quads != first) mark_shaded_span(builder);
    return result;
}

/* BORDER: side widths are one byte each in arg, left lowest; a is the radius
 * of the corners b marks, bit 0 top-left. */
static int draw_border(struct builder *builder, const struct item_box *box,
                       const struct Focal_DLItem *item)
{
    int x0 = command_coordinate(builder, box->x, 0);
    int y0 = command_coordinate(builder, box->y, 1);
    int x1 = command_coordinate(builder, box->x + box->width, 0);
    int y1 = command_coordinate(builder, box->y + box->height, 1);
    int width = x1 - x0, height = y1 - y0;
    int left = (int)(item->arg & 0xffu), right = (int)((item->arg >> 8) & 0xffu);
    int top = (int)((item->arg >> 16) & 0xffu), bottom = (int)(item->arg >> 24);
    unsigned int radius[4];
    int rc, i, circle[4];
    if (width <= 0 || height <= 0) return 0;
    const int hairline = (item->c & FOCAL_DL_PIXEL_BORDER) && builder->batch->raster_density > 1;
    left = minimum(left, width); right = minimum(right, width);
    top = minimum(top, height); bottom = minimum(bottom, height);
    for (i = 0; i < 4; ++i) {
        unsigned int requested = item->b >> i & 1u ? item->a : 0u;
        radius[i] = corner_extent(clamped_radius((float)requested, width, height),
                                  requested, width, height, &circle[i]);
    }
    for (i = 0; i < 4; ++i) {
        unsigned int adjacent;
        if (!radius[i]) continue;
        if (i == 0) adjacent = maximum(left, top);
        else if (i == 1) adjacent = maximum(right, top);
        else if (i == 2) adjacent = maximum(left, bottom);
        else adjacent = maximum(right, bottom);
        if (!adjacent) continue;
        rc = corner_quad(builder, (unsigned int)i, x0, y0, x1, y1,
                         radius[i], adjacent, circle[i], item->rgba, hairline);
        if (rc) return -1;
    }
    if (hairline) {
        unsigned int x, y;
        const int d = builder->batch->raster_density;
        if (shape_cell(builder->batch, SHAPE_KIND_HAIRLINE, d, 1, &x, &y)) return -1;
        /* Each quad spans one layout point. The atlas covers just its outer texel. */
        if (top && append_quad(builder, x0+radius[0], y0, x1-radius[1], y0+1,
                               x+d, y, x+d, y+d, item->rgba, 0)) return -1;
        if (bottom && append_quad(builder, x0+radius[2], y1-1, x1-radius[3], y1,
                                  x+d, y+d, x+d, y, item->rgba, 0)) return -1;
        if (left && append_quad(builder, x0, y0+(radius[0] ? radius[0] : !!top),
                                x0+1, y1-(radius[2] ? radius[2] : !!bottom),
                                x, y+d, x+d, y+d, item->rgba, 0)) return -1;
        if (right && append_quad(builder, x1-1, y0+(radius[1] ? radius[1] : !!top),
                                 x1, y1-(radius[3] ? radius[3] : !!bottom),
                                 x+d, y+d, x, y+d, item->rgba, 0)) return -1;
        return 0;
    }
    rc = solid_box(builder, x0 + (int)radius[0], y0,
                   x1 - (int)radius[1], y0 + top, item->rgba);
    if (rc) return -1;
    rc = solid_box(builder, x0 + (int)radius[2], y1 - bottom,
                   x1 - (int)radius[3], y1, item->rgba);
    if (rc) return -1;
    rc = solid_box(builder, x0, radius[0] ? y0 + (int)radius[0] : y0 + top,
                   x0 + left, radius[2] ? y1 - (int)radius[2] : y1 - bottom, item->rgba);
    if (rc) return -1;
    return solid_box(builder, x1 - right, radius[1] ? y0 + (int)radius[1] : y0 + top,
                     x1, radius[3] ? y1 - (int)radius[3] : y1 - bottom, item->rgba);
}

/* One shadow piece: texel rectangle (u0,v0)-(u1,v1) of the shadow tile at
 * screen rectangle (x0,y0)-(x1,y1). Corners map the falloff texels to their
 * own corner; each edge samples one plateau texel beyond its falloff. */
static int shadow_quad(struct builder *builder, int x0, int y0, int x1, int y1,
                       int u0, int v0, int u1, int v1, uint32_t rgba)
{
    return append_quad(builder, x0, y0, x1, y1, u0, v0, u1, v1, rgba, 0);
}

/* SHADOW: a is the blur radius, arg the vertical offset as a signed value.
 * As a blurred box, the shadow is half its color at the box's edge and fades
 * across a band of the blur radius on each side, out to nothing and in to
 * the full color; corners are the product of their two edges. A box smaller
 * than the band narrows it. */
static int draw_shadow(struct builder *builder, const struct item_box *box,
                       const struct Focal_DLItem *item)
{
    const uint32_t rgba = item->rgba;
    const int32_t offset_y = (int32_t)item->arg;
    unsigned int tile_x, tile_y;
    int r, f, x0, y0, x1, y1, tx, ty, bx0, by0, bx1, by1;
    if (!item->a || !(box->width > 0.0f && box->height > 0.0f))
        return 0;
    bx0 = command_coordinate(builder, box->x, 0);
    by0 = command_coordinate(builder, box->y, 1) + offset_y;
    bx1 = command_coordinate(builder, box->x + box->width, 0);
    by1 = command_coordinate(builder, box->y + box->height, 1) + offset_y;
    r = (int)item->a;
    if (2 * r > bx1 - bx0) r = (bx1 - bx0) / 2;
    if (2 * r > by1 - by0) r = (by1 - by0) / 2;
    if (r <= 0) return 0;
    f = 2 * r; /* the band: r outside the edge and r inside */
    /* Gaussian coverage is low frequency: a blur wider than the largest cell
     * (with its two plateau texels) stretches that cell over the band, and the
     * atlas's linear sampler reconstructs it. */
    int t = minimum(r, FOCAL_LAYER_GL_RADIUS - 2);
    if (shape_cell(builder->batch, SHAPE_KIND_SHADOW, (unsigned int)t + 2u,
                   (unsigned int)t, &tile_x, &tile_y)) return -1;
    x0 = bx0 - r;
    y0 = by0 - r;
    x1 = bx1 + r;
    y1 = by1 + r;
    tx = (int)tile_x;
    ty = (int)tile_y;
    /* Corners: texel u runs from the outer edge inward, as corner_quad maps. */
    if (shadow_quad(builder, x0, y0, x0 + f, y0 + f, tx, ty, tx + t, ty + t, rgba) ||
        shadow_quad(builder, x1 - f, y0, x1, y0 + f, tx + t, ty, tx, ty + t, rgba) ||
        shadow_quad(builder, x0, y1 - f, x0 + f, y1, tx, ty + t, tx + t, ty, rgba) ||
        shadow_quad(builder, x1 - f, y1 - f, x1, y1, tx + t, ty + t, tx, ty, rgba))
        return -1;
    /* Edges: the falloff varies across the edge's width, and the plateau
     * texel varies along its length. */
    if (shadow_quad(builder, x0 + f, y0, x1 - f, y0 + f, tx + t, ty, tx + t + 1, ty + t, rgba) ||
        shadow_quad(builder, x0 + f, y1 - f, x1 - f, y1, tx + t, ty + t, tx + t + 1, ty, rgba) ||
        shadow_quad(builder, x0, y0 + f, x0 + f, y1 - f, tx, ty + t, tx + t, ty + t + 1, rgba) ||
        shadow_quad(builder, x1 - f, y0 + f, x1, y1 - f, tx + t, ty + t, tx, ty + t + 1, rgba))
        return -1;
    return shadow_quad(builder, x0 + f, y0 + f, x1 - f, y1 - f, 1, 1, 1, 1, rgba);
}

static void reset_shapes(struct Focal_LayerGL *batch)
{
    /* The reserved solid tile and GPU texture stay in place. */
    batch->shape_count = 0;
    batch->shelf_x = 8;
    batch->shelf_y = 0;
    batch->shelf_height = 8;
    batch->shapes_uploaded = 0;
    batch->shape_atlas_full = 0;
}

void Focal_LayerGL_init(struct Focal_LayerGL *batch)
{
    unsigned int i, j;
    Focal_LayerGL_initStorage(batch);
    batch->target = 0;
    batch->draw_vectors = 0;
    batch->image_count = 0;
    batch->custom_live = batch->custom_failed = 0;
    batch->viewport_width = batch->viewport_height = 0;
    batch->viewport_scale = 0;
    batch->quads = 0;
    batch->span_count = 0;
    memset(batch->shaded_spans, 0, sizeof batch->shaded_spans);
    batch->custom_count = 0;
    batch->cover_count = 0;
    batch->glyph_wants = 0;
    batch->glyph_pages = 0;
    batch->blank_glyphs = 0;
    batch->unfit_texts = 0;
    batch->glyph_lookups = 0;
    batch->blank_layer_count = 0;
    batch->blank_layer_overflow = 0;
    batch->draw_count = 0;
    reset_shapes(batch);
    batch->textures[0] = 0;
    batch->textures[1] = 0;
    batch->textures[2] = 0;
    batch->glyph_allocated = batch->glyph_uploaded = 0;
    batch->buffers[0] = batch->buffers[1] = 0;
    for (i = 0; i < FOCAL_LAYER_GL_ATLAS * FOCAL_LAYER_GL_ATLAS; ++i) batch->atlas[i] = 0;
    for (j = 0; j < 8; ++j)
        for (i = 0; i < 8; ++i) batch->atlas[j * FOCAL_LAYER_GL_ATLAS + i] = 255;
}

static int draw_layer(struct builder *builder, uint16_t index, unsigned int nesting,
                      float parent_opacity, unsigned int parent_dim);

/* `layer` drew a blank glyph or a missing image. */
static void note_blank(struct Focal_LayerGL *batch, uint16_t layer)
{
    for (unsigned int i = 0; i < batch->blank_layer_count; ++i)
        if (batch->blank_layers[i] == layer) return;
    if (batch->blank_layer_count < FOCAL_LAYER_GL_BLANK_LAYERS)
        batch->blank_layers[batch->blank_layer_count++] = layer;
    else
        batch->blank_layer_overflow = 1;
}

static const struct x70_glyph *find_glyph(struct Focal_LayerGL *batch, const struct x70_glyphs *atlas,
                                          unsigned int code, unsigned int size)
{
    ++batch->glyph_lookups;
    return x70_glyphs_find(atlas, code, size);
}

/* Only consulted on a miss. Prefer the original, uncondensed cell for a
 * fitted label, then the resident cell closest in height and width. */
static __attribute__((cold, noinline)) const struct x70_glyph *substitute_glyph(
    struct Focal_LayerGL *batch, const struct x70_glyphs *atlas, unsigned int code, unsigned int size)
{
    int height = X70_GLYPH_HEIGHT(size), width = X70_GLYPH_WIDTH(size);
    const struct x70_glyph *best = 0;
    int distance = 1024;
    if (width != height && (best = find_glyph(batch, atlas, code, height))) return best;
    for (unsigned int i = 0; i < atlas->count; ++i) {
        const struct x70_glyph *cell = &atlas->glyphs[i];
        if (cell->code != code || X70_GLYPH_STYLE(cell->size) != X70_GLYPH_STYLE(size)) continue;
        int dx = (int)X70_GLYPH_WIDTH(cell->size) - width;
        int dy = (int)X70_GLYPH_HEIGHT(cell->size) - height;
        int score = maximum(dx, -dx) + 2 * maximum(dy, -dy);
        if (score < distance) { best = cell; distance = score; }
    }
    return best;
}

_Static_assert(FOCAL_DL_SUBPIXEL == X70_GLYPH_SUBPIXEL, "text and glyph units must match");

/* A text run's layer map, read once per run. */
struct text_map {
    float scale_x, scale_y, x, y;
    int project;
};

static int round_glyph_ratio(int value, unsigned int numerator, unsigned int denominator)
{
    if (!denominator) return 0;
    int scaled = value * (int)numerator;
    int half = (int)(denominator / 2u);
    return (scaled + (scaled < 0 ? -half : half)) / (int)denominator;
}

static void text_project(const struct text_map *map, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = rounded(map->scale_x * (float)*x0 + map->x);
    *y0 = rounded(map->scale_y * (float)*y0 + map->y);
    *x1 = rounded(map->scale_x * (float)*x1 + map->x);
    *y1 = rounded(map->scale_y * (float)*y1 + map->y);
}

/* A text's glyph run (focal_display_list.h): slot i is 1 + the index of
 * the text's i-th glyph in the atlas, or 0 when the atlas lacked it. */
_Static_assert(X70_GLYPHS_MAX < 1u << FOCAL_DL_RUN_SLOT_BITS, "a run slot holds 1 + any glyph index");

static unsigned int run_stamp(unsigned int generation)
{
    return generation & 0xffffffu;
}

static unsigned int run_half(const unsigned char *bytes)
{
    return bytes[0] | (unsigned int)bytes[1] << 8;
}

static const struct x70_glyph *run_glyph(const struct x70_glyphs *glyphs,
                                         const unsigned char *run, unsigned int i)
{
    const unsigned int bit = FOCAL_DL_RUN_SLOT_BITS * i;
    const unsigned int index =
        run_half(run + FOCAL_DL_RUN_HEADER + bit / 8u) >> (bit % 8u) & 0x3ffu;
    return index ? &glyphs->glyphs[index - 1u] : 0;
}

static int16_t clamp_available(int available)
{
    return (int16_t)(available < INT16_MIN ? INT16_MIN : available > INT16_MAX ? INT16_MAX : available);
}

/* 1 when `run` holds the glyphs of generation `generation` of the atlas. */
static int run_current(const unsigned char *run, unsigned int generation)
{
    const unsigned int stamp = run_stamp(generation);
    return stamp && (run[0] | (unsigned int)run[1] << 8 | (unsigned int)run[2] << 16) == stamp;
}

/* The glyph size a run was resolved at, with the style of `size`. */
static unsigned int run_size(const unsigned char *run, unsigned int size)
{
    return (size & ~0xffffu) | run_half(run + 4);
}

static int run_available(const unsigned char *run)
{
    return (int16_t)run_half(run + 6);
}

/* `run` with its text's glyphs at glyph size `size`, looked up only when the
 * run was resolved at another size or width, or against another generation
 * of the atlas. 0 when no run can be kept: an atlas without a generation, or
 * a text whose code points do not fill its slots (malformed UTF-8). */
static const unsigned char *text_run(struct builder *builder, unsigned char *run, const char *cursor,
                                     const char *end, unsigned int size, int16_t available)
{
    const struct x70_glyphs *glyphs = builder->glyphs;
    const unsigned int stamp = run_stamp(glyphs->generation);
    const unsigned int atlas_size = x70_glyphs_atlas_size(size);
    const unsigned int slots = FOCAL_DL_RUN_SLOTS(run);
    unsigned char *slot_bytes = run + FOCAL_DL_RUN_HEADER;
    unsigned int i = 0;
    if (!stamp) return 0;
    if (run_current(run, glyphs->generation) && run_size(run, size) == size &&
        run_available(run) == available)
        return run;
    run[0] = run[1] = run[2] = 0;
    memset(slot_bytes, 0, FOCAL_DL_RUN_BYTES(slots) - FOCAL_DL_RUN_HEADER);
    for (; cursor < end; ++i) {
        const unsigned int code = x70_utf8_next(&cursor, end);
        if (i >= slots) return 0;
        const struct x70_glyph *glyph = find_glyph(builder->batch, glyphs, code, atlas_size);
        const unsigned int index = glyph ? (unsigned int)(glyph - glyphs->glyphs) + 1u : 0;
        if (index > X70_GLYPHS_MAX) return 0;
        const unsigned int bit = FOCAL_DL_RUN_SLOT_BITS * i;
        const unsigned int shifted = index << (bit % 8u);
        slot_bytes[bit / 8u] |= (unsigned char)shifted;
        slot_bytes[bit / 8u + 1u] |= (unsigned char)(shifted >> 8);
    }
    if (i != slots) return 0;
    run[4] = (unsigned char)size;
    run[5] = (unsigned char)(size >> 8);
    run[6] = (unsigned char)available;
    run[7] = (unsigned char)((uint16_t)available >> 8);
    run[0] = (unsigned char)stamp;
    run[1] = (unsigned char)(stamp >> 8);
    run[2] = (unsigned char)(stamp >> 16);
    return run;
}

/* A missing cell has no exact ink bounds yet. Allow the full offset and
 * bitmap range of an atlas cell, including synthetic weight. */
static __attribute__((cold, noinline)) int missing_glyph_may_draw(const struct builder *builder, const struct text_map *map,
                                  int pen, int y, unsigned int weight)
{
    int x0 = pen + SCHAR_MIN, x1 = pen + SCHAR_MAX + UCHAR_MAX + (int)weight;
    int y0 = y + SCHAR_MIN, y1 = y + SCHAR_MAX + UCHAR_MAX;
    if (map->project) text_project(map, &x0, &y0, &x1, &y1);
    const short *clip = builder->clips[builder->depth];
    return x0 != x1 && y0 != y1 && maximum(x0, x1) > clip[0] &&
           minimum(x0, x1) < clip[2] && maximum(y0, y1) > clip[1] &&
           minimum(y0, y1) < clip[3];
}

static int append_text_quad(struct builder *builder, const struct text_map *map,
                             const struct x70_glyph *glyph, uint32_t paint,
                             int x0, int y0, int x1, int y1)
{
    if (x1 <= x0 || y1 <= y0) return 0;
    if (map->project) text_project(map, &x0, &y0, &x1, &y1);
    return append_mapped_quad(builder, x0, y0, x1, y1, glyph->x, glyph->y,
                              glyph->x + glyph->w, glyph->y + glyph->h,
                              paint, paint, 0, 1u + glyph->page);
}

/* The pen width `text` advances at `size`, computed as draw_text advances it.
 * -1 while a glyph it needs is not in the atlas: the text cannot be measured
 * yet, and its layout was made from estimates. */
static __attribute__((cold, noinline)) int text_pen_width(
    struct Focal_LayerGL *batch, const struct x70_glyphs *glyphs, const unsigned char *run,
    const char *text, const char *end, unsigned int size, int letter_spacing)
{
    const unsigned int atlas_size = x70_glyphs_atlas_size(size);
    const int tracking = glyphs->tracking * X70_GLYPH_SUBPIXEL + letter_spacing;
    int width = 0;
    unsigned int slot = 0;
    /* The text's run holds its glyphs at the size it was resolved at. */
    if (run && (!run_current(run, glyphs->generation) || run_size(run, size) != size)) run = 0;
    while (text < end) {
        const unsigned int code = x70_utf8_next(&text, end);
        const struct x70_glyph *glyph =
            run ? run_glyph(glyphs, run, slot++) : find_glyph(batch, glyphs, code, atlas_size);
        if (!glyph) return -1;
        const int advance = atlas_size == size
            ? FM_Glyph_advance(glyph, tracking)
            : FM_Glyph_scaledAdvance(glyph, size, tracking);
        /* Fitting drops the fraction after adding each advance. */
        width = (width + advance) / FOCAL_DL_SUBPIXEL * FOCAL_DL_SUBPIXEL;
    }
    return width / FOCAL_DL_SUBPIXEL;
}

/* The size a fitted text draws at in `available` pixels: `size` when it
 * fits, else the first condense level that fits, else fully condensed. */
static __attribute__((cold, noinline)) unsigned int fit_text_size(
    struct Focal_LayerGL *batch, const struct x70_glyphs *glyphs, const unsigned char *run,
    const struct Focal_DLItem *item, const char *cursor, const char *end, unsigned int size,
    int letter_spacing, int available)
{
    if (text_pen_width(batch, glyphs, run, cursor, end, size, letter_spacing) <= available + 1)
        return size;
    for (unsigned int condense = 1; condense < X70_FONT_CONDENSE_MAX; ++condense) {
        const unsigned int candidate = x70_glyphs_font_size(
            X70_FONT_CONDENSED(item->a, condense), item->b);
        const int measured =
            text_pen_width(batch, glyphs, 0, cursor, end, candidate, letter_spacing);
        if (measured >= 0 && measured <= available) return candidate;
    }
    /* No level fits a text too long for the cell: condense it fully, as the
     * layout fit does. */
    return x70_glyphs_font_size(X70_FONT_CONDENSED(item->a, X70_FONT_CONDENSE_MAX), item->b);
}

static __attribute__((noinline)) int draw_text(struct builder *builder, const struct Focal_DLItem *item)
{
    const struct x70_glyphs *glyphs = builder->glyphs;
    const unsigned int length = FOCAL_DL_TEXT_LENGTH(item->arg);
    const short *clip = builder->clips[builder->depth];
    if (!glyphs || !length || !(item->rgba >> 24) ||
        clip[2] <= clip[0] || clip[3] <= clip[1]) return 0;
    const struct Focal_LayerMap *layer = builder->map;
    if (!(layer->opacity > 0.0f)) return 0;
    const unsigned int alpha = minimum(255, rounded((float)(item->rgba >> 24) * layer->opacity));
    const uint32_t paint = (dimmed(item->rgba, layer->dim) & 0xffffffu) | (alpha << 24);
    const char *cursor, *end;
    int letter_spacing = (int8_t)item->c * X70_GLYPH_SUBPIXEL;
    unsigned int size = x70_glyphs_font_size(item->a, item->b);
    const unsigned int weight = X70_FONT_IS_RASTER_STYLE(item->a) ? 0 : X70_FONT_WEIGHT(item->a);
    unsigned int blank = 0;
    struct text_map map = {
        .scale_x = layer->scale_x, .scale_y = layer->scale_y, .x = layer->x, .y = layer->y,
    };
    map.project = map.scale_x != 1.0f || map.scale_y != 1.0f;
    const int native_size = builder->batch->viewport_scale && map.project;
    int pen, y;
    if (native_size) {
        /* A native viewport rasterizes at physical size and draws the glyph
         * 1:1 from the projected origin. */
        int sh = rounded((float)X70_GLYPH_HEIGHT(size) * map.scale_y);
        int sw = rounded((float)X70_GLYPH_WIDTH(size) * map.scale_x);
        sh = maximum(1, minimum(99, sh));
        sw = maximum(1, minimum(sh, sw));
        size = X70_GLYPH_SIZE((unsigned int)sh, (unsigned int)sw);
        pen = rounded(map.scale_x * (float)item->x / FOCAL_DL_SUBPIXEL + map.x);
        y = rounded(map.scale_y * (float)item->y / FOCAL_DL_SUBPIXEL + map.y);
        letter_spacing = rounded(map.scale_x * (float)(letter_spacing / X70_GLYPH_SUBPIXEL)) *
                         X70_GLYPH_SUBPIXEL;
        map.project = 0;
    } else {
        pen = rounded((float)item->x / FOCAL_DL_SUBPIXEL + (map.project ? 0.0f : map.x));
        y = rounded((float)item->y / FOCAL_DL_SUBPIXEL + (map.project ? 0.0f : map.y));
    }
    unsigned int atlas_size = x70_glyphs_atlas_size(size);
    const int tracking = glyphs->tracking * X70_GLYPH_SUBPIXEL + letter_spacing;
    const int fits_in_clip = native_size || map.scale_x == 1.0f;
    pen *= FOCAL_DL_SUBPIXEL;
    cursor = Focal_DL_text(builder->tree->arena, item);
    end = cursor + length;
    /* Layout fits a text to its clip with the metrics the atlas holds at that
     * moment, but a text first drawn while its glyphs are still being
     * rasterized is laid out with estimated advances: those are narrower than
     * the real ones, so the fit leaves a value too wide to fit its cell, or
     * condensed too little. The layer keeps that decision until something
     * lays it out again, so fit the completed text here, once, before the
     * glyphs it draws are advanced. */
    unsigned char *kept = Focal_DL_textRun(builder->tree->arena, item);
    int16_t available = 0;
    if ((item->a & X70_FONT_FIT) && builder->depth && fits_in_clip) {
        /* The run keeps the size the text was fitted to, while its width
         * and the atlas are unchanged. A native-size text's cell follows its
         * scale, so it is fitted again. */
        available = clamp_available(builder->clip_right[builder->depth] - pen / FOCAL_DL_SUBPIXEL);
        if (!native_size && run_current(kept, glyphs->generation) &&
            run_available(kept) == available)
            size = run_size(kept, size);
        else
            size = fit_text_size(builder->batch, glyphs, kept, item, cursor, end, size,
                                 letter_spacing, available);
        atlas_size = x70_glyphs_atlas_size(size);
    }
    const unsigned char *run = text_run(builder, kept, cursor, end, size, available);
    unsigned int slot = 0;
    while (cursor < end) {
        unsigned int code = x70_utf8_next(&cursor, end);
        const struct x70_glyph *glyph = run ? run_glyph(glyphs, run, slot++)
                                            : find_glyph(builder->batch, glyphs, code, atlas_size);
        const int pixel_pen = pen / FOCAL_DL_SUBPIXEL;
        int advance;
        int x0, y0, x1, y1;
        if (glyph && atlas_size == size) {
            advance = FM_Glyph_advance(glyph, tracking);
            x0 = pixel_pen + glyph->left;
            y0 = y + glyph->top;
            x1 = x0 + (glyph->texels_per_pixel > 1 ? glyph->w / glyph->texels_per_pixel : glyph->w);
            y1 = y0 + (glyph->texels_per_pixel > 1 ? glyph->h / glyph->texels_per_pixel : glyph->h);
        } else {
            if (!glyph) {
                ++blank;
                if (builder->batch->glyph_wants)
                    (void)x70_glyph_wants_add(builder->batch->glyph_wants, code, atlas_size);
                /* A different-sized substitute still counts as incomplete. */
                if (missing_glyph_may_draw(builder, &map, pixel_pen, y, weight)) {
                    note_blank(builder->batch, builder->layer);
                    ++builder->batch->blank_glyphs;
                }
                glyph = substitute_glyph(builder->batch, glyphs, code, atlas_size);
                if (!glyph) {
                    pen += FM_Glyph_estimatedAdvance(size, tracking);
                    continue;
                }
            }
            const unsigned int width = X70_GLYPH_WIDTH(size), height = X70_GLYPH_HEIGHT(size);
            const unsigned int glyph_width = X70_GLYPH_WIDTH(glyph->size);
            const unsigned int glyph_height = X70_GLYPH_HEIGHT(glyph->size);
            /* An XPP atlas glyph is keyed by height alone and scaled to the cell. */
            if (X70_GLYPH_WIDTH(size) != X70_GLYPH_HEIGHT(size) || builder->batch->viewport_scale ||
                glyph->size != size)
                advance = FM_Glyph_scaledAdvance(glyph, size, tracking);
            else
                advance = FM_Glyph_advance(glyph, tracking);
            const int density = glyph->texels_per_pixel ? glyph->texels_per_pixel : 1;
            x0 = pixel_pen + round_glyph_ratio(glyph->left, width, glyph_width);
            y0 = y + round_glyph_ratio(glyph->top, height, glyph_height);
            x1 = pixel_pen + round_glyph_ratio(glyph->left + glyph->w / density, width, glyph_width);
            y1 = y + round_glyph_ratio(glyph->top + glyph->h / density, height, glyph_height);
        }
        {
            const unsigned int first = builder->batch->quads;
            int rc = append_text_quad(builder, &map, glyph, paint, x0, y0, x1, y1);
            if (rc) return rc;
            for (unsigned int offset = 1; offset <= weight; ++offset) {
                rc = append_text_quad(builder, &map, glyph, paint,
                                      x0 + (int)offset, y0, x1 + (int)offset, y1);
                if (rc) return rc;
            }
            /* Clipped glyphs and spaces emit no quad and do not keep a
             * whole atlas page resident for the current frame. */
            if (builder->batch->quads != first)
                builder->batch->glyph_pages |= 1u << glyph->page;
        }
        /* Glyph quads advance by whole pixels, toward zero, including when
         * fractional metrics or negative tracking are supplied. */
        pen += advance / FOCAL_DL_SUBPIXEL * FOCAL_DL_SUBPIXEL;
    }
    if ((item->a & X70_FONT_FIT) && !blank && builder->depth && fits_in_clip &&
        pen / FOCAL_DL_SUBPIXEL > builder->clip_right[builder->depth] + 1)
        ++builder->batch->unfit_texts;
    return 0;
}

/* Texture rows of `vector`'s top and bottom edges: pages whose renderer
 * stores rows upward hold a cell's top row last. */
static void cell_rows(const struct x70_vector_atlases *atlases, unsigned int texture,
                      const struct x70_vector *vector, int *top, int *bottom)
{
    const struct x70_vectors *cache = x70_vector_atlas(atlases, texture);
    const int up = cache && cache->rows_bottom_up;
    *top = up ? vector->y + vector->h : vector->y;
    *bottom = up ? vector->y : vector->y + vector->h;
}

/* A cropped atlas cell covers the ink's sub-rect of the image box, so the
 * artwork keeps the offset it had in its canvas. */
static void cropped_box(const struct x70_vector *vector, const struct item_box *box,
                        float *x0, float *y0, float *x1, float *y1)
{
    *x0 = box->x;
    *y0 = box->y;
    *x1 = box->x + box->width;
    *y1 = box->y + box->height;
    if (!vector || !vector->canvas_w || !vector->canvas_h) return;
    *x0 = box->x + box->width * (float)vector->origin_x / vector->canvas_w;
    *x1 = box->x + box->width * (float)(vector->origin_x + vector->w) / vector->canvas_w;
    *y0 = box->y + box->height * (float)vector->origin_y / vector->canvas_h;
    *y1 = box->y + box->height * (float)(vector->origin_y + vector->h) / vector->canvas_h;
}

/* IMAGE: arg is the asset id and a the stock place's paint set; a zero tint
 * is white. The image fills its box: stock artwork is rasterized at the box's
 * size in the output's pixels, and an entry that fills any width (an owned
 * icon) is stretched. */
static int draw_image(struct builder *builder, const struct item_box *box,
                      const struct Focal_DLItem *item)
{
    unsigned int id = item->arg;
    unsigned int paint_set = item->a;
    unsigned int height = Focal_DL_imagePixels(item->h, builder->view_scale_y), texture = 0;
    unsigned int width = Focal_DL_imagePixels(item->w, builder->view_scale_x);
    const struct x70_vector *vector;
    const uint32_t tint = item->rgba ? item->rgba : 0xffffffffu;
    float left, top, right_edge, bottom_edge;
    int x, y, right, bottom;

    if (!id || !height) return 0;
    vector = 0;
    unsigned int density = builder->batch->raster_density;
    if (builder->vectors && density > 1)
        vector = x70_vector_atlases_find_painted(builder->vectors, id, height * density,
                                                  width * density, paint_set, &texture);
    if (builder->vectors && !vector)
        vector = x70_vector_atlases_find_painted(builder->vectors, id, height, width, paint_set, &texture);
    if (builder->vectors && !vector) return 0;
    cropped_box(vector, box, &left, &top, &right_edge, &bottom_edge);
    x = command_coordinate(builder, left, 0);
    y = command_coordinate(builder, top, 1);
    right = command_coordinate(builder, right_edge, 0);
    bottom = command_coordinate(builder, bottom_edge, 1);
    /* Both corners' rounding can differ from the size's by a pixel: the cell
     * draws texel for pixel. */
    if (!vector && builder->map == &builder->native) {
        if (absolute(right - x - (int)width) <= 1) right = x + (int)width;
        if (absolute(bottom - y - (int)height) <= 1) bottom = y + (int)height;
    }
    if (builder->vectors) {
        int top_row, bottom_row;
        cell_rows(builder->vectors, texture, vector, &top_row, &bottom_row);
        return append_quad(builder, x, y, right, bottom,
                           vector->x, top_row, vector->x + vector->w, bottom_row,
                           tint, FOCAL_LAYER_GL_VECTOR_TEXTURE + texture);
    }
    unsigned int quad = builder->batch->quads;
    builder->active_span = -1;
    int result = append_quad(builder, x, y, right, bottom, 0, 0, 0, 0, tint, 0);
    if (!result && builder->batch->quads != quad) {
        unsigned int index = builder->batch->image_count++;
        builder->batch->images[index].id = id;
        builder->batch->images[index].height = height;
        builder->batch->images[index].width = width;
        builder->batch->images[index].paint_set = paint_set;
        builder->batch->images[index].quad = quad;
        builder->batch->images[index].span = builder->active_span;
        builder->batch->images[index].layer = builder->layer;
        builder->batch->images[index].count = builder->batch->quads - quad;
        builder->batch->images[index].split = builder->splitter != 0;
        short *bounds = builder->batch->images[index].box;
        if (builder->map->scale_x != 1.0f || builder->map->scale_y != 1.0f) {
            x = screen_coordinate(builder, (float)x, 0);
            y = screen_coordinate(builder, (float)y, 1);
            right = screen_coordinate(builder, (float)right, 0);
            bottom = screen_coordinate(builder, (float)bottom, 1);
        }
        bounds[0] = (short)x; bounds[1] = (short)y;
        bounds[2] = (short)right; bounds[3] = (short)bottom;
    }
    builder->active_span = -1;
    return result;
}

static int push_screen_clip(struct builder *builder, int x0, int y0, int x1, int y1)
{
    if (builder->depth >= CLIP_DEPTH) return -1;
    FM_Rect_toBox(builder->clips[builder->depth + 1],
                  FM_Rect_intersect(FM_Rect_fromBox(builder->clips[builder->depth]),
                                    (struct FM_Rect){x0, y0, x1, y1}));
    builder->clip_right[++builder->depth] = (short)x1;
    builder->active_span = -1;
    return 0;
}

/* Intersect the clip with `box` mapped by `map`, and push it. */
static int push_clip(struct builder *builder, const struct Focal_LayerMap *map,
                     const struct item_box *box)
{
    builder->map = map;
    const int x0 = screen_coordinate(builder, box->x, 0);
    const int y0 = screen_coordinate(builder, box->y, 1);
    const int x1 = screen_coordinate(builder, box->x + box->width, 0);
    const int y1 = screen_coordinate(builder, box->y + box->height, 1);
    return push_screen_clip(builder, minimum(x0, x1), minimum(y0, y1),
                             maximum(x0, x1), maximum(y0, y1));
}

static void pop_clips(struct builder *builder, unsigned int depth)
{
    if (builder->depth == depth) return;
    builder->depth = depth;
    builder->active_span = -1;
}

static struct Focal_LayerGLCommand *append_command(struct builder *builder, uint32_t id)
{
    struct Focal_LayerGL *batch = builder->batch;
    if (batch->span_count >= FOCAL_LAYER_GL_SPANS || batch->custom_count >= FOCAL_LAYER_GL_SPANS) return 0;
    struct Focal_LayerGLSpan *span = &batch->spans[batch->span_count++];
    span->texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE;
    span->first = (unsigned short)batch->custom_count++;
    span->count = 0;
    builder->active_span = -1;
    struct Focal_LayerGLCommand *command = &batch->custom[span->first];
    *command = (struct Focal_LayerGLCommand){.id = id};
    return command;
}

static void custom_frame(const struct builder *builder, const struct Focal_LayerMap *map,
                         const struct item_box *box, int exact_map,
                         struct Focal_LayerGLCustomFrame *frame)
{
    *frame = (struct Focal_LayerGLCustomFrame){
        .x = map->x + map->scale_x * box->x, .y = map->y + map->scale_y * box->y,
        .scale_x = map->scale_x, .scale_y = map->scale_y,
        .local_width = box->width, .local_height = box->height, .opacity = map->opacity,
        .light = (float)(255u - map->dim) / 255.0f,
        .batch = builder->batch, .width = builder->clips[0][2], .height = builder->clips[0][3],
        .split_filter = builder->splitter ? builder->splitter->filter : 0,
        .split_state = builder->splitter ? builder->splitter->state : 0,
    };
    int x0 = rounded(frame->x), y0 = rounded(frame->y);
    int x1 = rounded(frame->x + frame->local_width * frame->scale_x);
    int y1 = rounded(frame->y + frame->local_height * frame->scale_y);
    if (!exact_map && (map->scale_x != 1.0f || map->scale_y != 1.0f)) {
        x0 = screen_coordinate(builder, (float)rounded(box->x), 0);
        y0 = screen_coordinate(builder, (float)rounded(box->y), 1);
        x1 = screen_coordinate(builder, (float)rounded(box->x + box->width), 0);
        y1 = screen_coordinate(builder, (float)rounded(box->y + box->height), 1);
    }
    frame->box[0] = (short)minimum(x0, x1); frame->box[1] = (short)minimum(y0, y1);
    frame->box[2] = (short)maximum(x0, x1); frame->box[3] = (short)maximum(y0, y1);
    memcpy(frame->scissor, builder->clips[builder->depth], sizeof frame->scissor);
}

static int draw_custom(struct builder *builder, const struct item_box *box, const struct Focal_DLItem *item)
{
    struct Focal_LayerGLCommand *command = append_command(builder, item->arg);
    if (!command) return -1;
    custom_frame(builder, builder->map, box, 0, &command->frame);
    command->frame.span = (unsigned short)(builder->batch->span_count - 1);
    return Focal_LayerGL_copyPayload(builder->batch, &command->frame,
        Focal_DL_customPayload(builder->tree->arena, item), Focal_DL_customSize(item));
}

static int draw_item(struct builder *builder, struct layer_state *state,
                     const struct Focal_DLItem *item)
{
    const enum Focal_DLOp op = FOCAL_DL_OP(item);
    const struct Focal_LayerMap *map = (item->op & FOCAL_DL_IN_FRAME) ?
        &state->frame : &state->content;
    builder->map = map;
    if (op == FOCAL_DL_TEXT) return draw_text(builder, item);
    struct item_box box;
    box.x = (float)item->x / FOCAL_DL_SUBPIXEL;
    box.y = (float)item->y / FOCAL_DL_SUBPIXEL;
    box.width = (float)item->w / FOCAL_DL_SUBPIXEL;
    box.height = (float)item->h / FOCAL_DL_SUBPIXEL;
    if ((op == FOCAL_DL_IMAGE || (op == FOCAL_DL_RECT && !item->arg)) &&
        (builder->view_scale_x != 1.0f || builder->view_scale_y != 1.0f))
        native_box(builder, &box);
    /* The layer's first frame rectangle is its cover, as its own element's
     * first command was. */
    if (op == FOCAL_DL_RECT && (item->op & FOCAL_DL_IN_FRAME) && !state->covered &&
        !builder->filters) {
        state->covered = 1;
        if ((state->layer->model.flags & FOCAL_LAYER_OPAQUE) && map->opacity >= 1.0f)
            record_cover(builder, &box);
    }
    /* A transparent layer paints nothing: its paint items emit no quads. Clip
     * items still run so clip state stays balanced. */
    const short *clip = builder->clips[builder->depth];
    if (Focal_DLOp_paints(op) &&
        (map->opacity <= 0.0f || clip[2] <= clip[0] || clip[3] <= clip[1])) return 0;
    switch (op) {
    case FOCAL_DL_CUSTOM:
        return draw_custom(builder, &box, item);
    case FOCAL_DL_RECT:
        return draw_rectangle(builder, &box, item);
    case FOCAL_DL_GRADIENT:
        return draw_gradient(builder, &box, item);
    case FOCAL_DL_BORDER:
        return draw_border(builder, &box, item);
    case FOCAL_DL_IMAGE:
        return draw_image(builder, &box, item);
    case FOCAL_DL_SHADOW:
        return draw_shadow(builder, &box, item);
    case FOCAL_DL_CLIP_PUSH:
        return push_clip(builder, map, &box);
    case FOCAL_DL_CLIP_POP:
        if (builder->depth) pop_clips(builder, builder->depth - 1);
        return 0;
    case FOCAL_DL_SUBLAYER: {
        if (item->arg >= builder->tree->count) return -1;
        const struct Focal_Layer *child = &builder->tree->layers[item->arg];
        /* Motion may remove or reparent a child after its parent's layout.
         * Match the hit-test walk: an inline reference belongs only to a live
         * inline child of this layer, including when a free slot is reused. */
        if (!child->model.id || !(child->model.flags & FOCAL_LAYER_INLINE) ||
            child->model.parent != (uint16_t)(state->layer - builder->tree->layers)) return 0;
        return draw_layer(builder, (uint16_t)item->arg, state->nesting + 1, state->opacity,
                          state->frame.dim);
    }
    default:
        /* FOCAL_DL_HIT and FOCAL_DL_FOCUS draw nothing. */
        return 0;
    }
}

int Focal_LayerGL_prepareShapes(struct Focal_LayerGL *batch,
                                const struct Focal_LayerTree *tree)
{
    struct builder builder = {0};
    struct layer_state state = {0};
    builder.batch = batch;
    builder.tree = tree;
    builder.active_span = -1;
    state.frame = state.content = identity;
    state.covered = 1;
    /* The empty clip emits no quads; the paint routines still prepare their
     * atlas cells through the same sizing path used by ordinary batching. */
    for (unsigned int i = 0; i < tree->capacity; ++i) {
        const struct Focal_Layer *layer = &tree->layers[i];
        if (!layer->model.id) continue;
        state.layer = layer;
        for (unsigned int j = 0; j < layer->model.content.count; ++j) {
            const struct Focal_DLItem *item = &tree->arena->items[layer->model.content.first + j];
            enum Focal_DLOp op = FOCAL_DL_OP(item);
            if ((op == FOCAL_DL_RECT || op == FOCAL_DL_BORDER || op == FOCAL_DL_SHADOW) &&
                draw_item(&builder, &state, item)) return -1;
        }
    }
    return 0;
}

struct active_layer_filter {
    struct filter_scope scope;
    const struct filter_scope *outer_splitter;
    struct Focal_LayerGLCommand *opening;
    float outer_opacity_scale;
};

static __attribute__((noinline)) int begin_layer_filter(
    struct builder *builder, struct layer_state *state,
    const struct Focal_LayerGLFilter *filter, unsigned int clip_depth,
    struct active_layer_filter *active)
{
    const struct Focal_Layer *layer = state->layer;
    const struct item_box frame_box = {0.0f, 0.0f, layer->model.width, layer->model.height};
    struct Focal_LayerGLCustomFrame frame;
    custom_frame(builder, &state->frame, &frame_box, 1, &frame);
    const struct Focal_LayerGLFilterInput input = {
        .tree = builder->tree, .layer_id = layer->model.id, .frame = &frame,
        .ancestor_clip = builder->clips[clip_depth],
    };
    const struct filter_scope *ancestor = builder->filters;
    while (ancestor && ancestor->filter != filter) ancestor = ancestor->parent;
    struct Focal_LayerGLFilterOutput output = {0};
    const int result = filter->begin(&input, ancestor ? ancestor->state : 0, &output);
    if (result <= 0) return result;
    if (memcmp(frame.scissor, builder->clips[builder->depth], sizeof frame.scissor) &&
        push_screen_clip(builder, frame.scissor[0], frame.scissor[1],
                         frame.scissor[2], frame.scissor[3])) return -1;
    active->opening = 0;
    if (output.drawer) {
        struct Focal_LayerGLCommand *opening = append_command(builder, output.drawer);
        if (!opening) return -1;
        opening->frame = frame;
        opening->frame.span = (unsigned short)(builder->batch->span_count - 1);
        if (Focal_LayerGL_copyPayload(builder->batch, &opening->frame, output.payload, output.payload_size))
            return -1;
        active->opening = opening;
    }
    active->scope = (struct filter_scope){filter, output.state, builder->filters};
    active->outer_splitter = builder->splitter;
    active->outer_opacity_scale = builder->opacity_scale;
    builder->filters = &active->scope;
    if (filter->split_quad) builder->splitter = &active->scope;
    state->covered = 1;
    if (filter->isolate_opacity && state->frame.opacity > 0.0f) {
        builder->opacity_scale /= state->frame.opacity;
        state->content.opacity = state->frame.opacity = 1.0f;
    }
    return 1;
}

static __attribute__((noinline)) int end_layer_filter(
    struct builder *builder, const struct active_layer_filter *active, int result)
{
    if (!result && active->opening) {
        struct Focal_LayerGLCommand *closing = append_command(builder, active->opening->id);
        if (!closing) result = -1;
        else {
            *closing = *active->opening;
            closing->frame.layer_end = 1;
            closing->frame.span = (unsigned short)(builder->batch->span_count - 1);
        }
    }
    builder->filters = active->scope.parent;
    builder->splitter = active->outer_splitter;
    builder->opacity_scale = active->outer_opacity_scale;
    return result;
}

static int draw_layer(struct builder *builder, uint16_t index, unsigned int nesting,
                      float parent_opacity, unsigned int parent_dim)
{
    const struct Focal_LayerTree *tree = builder->tree;
    const struct Focal_Layer *layer = &tree->layers[index];
    struct layer_state state;
    const unsigned int clip_depth = builder->depth;
    unsigned int i;
    uint16_t child;
    int rc = 0;
    if (layer->model.flags & FOCAL_LAYER_HIDDEN) return 0;
    if (nesting >= FOCAL_LAYER_GL_LAYER_DEPTH) return -1;
    state.layer = layer;
    state.nesting = nesting;
    state.covered = 0;
    Focal_Layer_mapsBelow(tree, index, parent_opacity, parent_dim, &state.frame, &state.content);
    state.opacity = state.frame.opacity;
    if (builder->view_scale_x != 1.0f || builder->view_scale_y != 1.0f) {
        state.content.scale_x *= builder->view_scale_x;
        state.content.x *= builder->view_scale_x;
        state.content.scale_y *= builder->view_scale_y;
        state.content.y *= builder->view_scale_y;
        state.frame.scale_x *= builder->view_scale_x;
        state.frame.x *= builder->view_scale_x;
        state.frame.scale_y *= builder->view_scale_y;
        state.frame.y *= builder->view_scale_y;
    }
    const struct Focal_LayerGLFilter *filter = layer->model.filter && state.frame.opacity > 0.0f ?
        Focal_LayerGL_filter(layer->model.filter) : 0;
    if (layer->model.flags & FOCAL_LAYER_MASKS_TO_BOUNDS) {
        const struct item_box frame_box = {0.0f, 0.0f, layer->model.width, layer->model.height};
        if (push_clip(builder, &state.frame, &frame_box)) return -1;
    }
    const short *clip = builder->clips[builder->depth];
    if (clip[2] <= clip[0] || clip[3] <= clip[1]) {
        pop_clips(builder, clip_depth);
        return 0;
    }
    if (builder->filters && builder->opacity_scale != 1.0f) {
        state.content.opacity *= builder->opacity_scale;
        state.frame.opacity *= builder->opacity_scale;
    }
    struct active_layer_filter active;
    const int filtering = filter ? begin_layer_filter(builder, &state, filter, clip_depth, &active) : 0;
    if (filtering < 0) return -1;

    /* Inline sublayers draw among these items: each item is this layer's. */
    for (i = 0; i < layer->model.content.count && !rc; ++i) {
        builder->layer = index;
        rc = draw_item(builder, &state, &tree->arena->items[layer->model.content.first + i]);
    }
    /* Hosted children draw after the layer's own items, in child order. */
    for (child = layer->model.first_child; !rc && child < tree->count;
         child = tree->layers[child].model.next_sibling) {
        if (!(tree->layers[child].model.flags & FOCAL_LAYER_INLINE))
            rc = draw_layer(builder, child, nesting + 1, state.opacity, state.frame.dim);
    }
    if (filtering) rc = end_layer_filter(builder, &active, rc);
    pop_clips(builder, clip_depth);
    return rc;
}

static int build_frame(struct Focal_LayerGL *batch, const struct Focal_LayerTree *tree,
                       int width, int height, const struct x70_glyphs *glyphs,
                       const struct x70_vector_atlases *vectors)
{
    struct builder builder;
    int clip_w, clip_h;
    batch->image_count = 0;
    batch->quads = 0;
    batch->span_count = 0;
    memset(batch->shaded_spans, 0, sizeof batch->shaded_spans);
    batch->custom_count = 0;
    batch->custom_payload_size = batch->custom_payload_wanted = 0;
    batch->cover_count = 0;
    batch->glyph_pages = 0;
    batch->blank_glyphs = 0;
    batch->unfit_texts = 0;
    batch->glyph_lookups = 0;
    batch->blank_layer_count = 0;
    batch->blank_layer_overflow = 0;
    builder.batch = batch;
    builder.tree = tree;
    builder.layer = 0;
    builder.glyphs = glyphs;
    builder.vectors = vectors;
    builder.map = &identity;
    builder.depth = 0;
    builder.filters = builder.splitter = 0;
    builder.opacity_scale = 1;
    builder.active_span = -1;
    builder.view_scale_x = 1.0f;
    builder.view_scale_y = 1.0f;
    clip_w = width;
    clip_h = height;
    if (batch->viewport_scale && batch->viewport_width && batch->viewport_height &&
        width > 0 && height > 0) {
        /* A native viewport: clip and map in its physical pixels. */
        builder.view_scale_x = (float)batch->viewport_width / (float)width;
        builder.view_scale_y = (float)batch->viewport_height / (float)height;
        clip_w = batch->viewport_width;
        clip_h = batch->viewport_height;
    }
    builder.clips[0][0] = 0;
    builder.clips[0][1] = 0;
    builder.clips[0][2] = (short)clip_w;
    builder.clips[0][3] = (short)clip_h;
    builder.clip_right[0] = (short)clip_w;
    const int result = tree->count && draw_layer(&builder, 0, 0, 1.0f, 0) ? -1 : 0;
    if (batch->custom_payloads && !batch->custom_payload_size) {
        batch->release(batch->custom_payloads);
        batch->custom_payloads = 0;
        batch->custom_payload_capacity = 0;
    }
    return result;
}

int Focal_LayerGL_build(struct Focal_LayerGL *batch, const struct Focal_LayerTree *tree,
                       int width, int height, const struct x70_glyphs *glyphs,
                       const struct x70_vector_atlases *vectors)
{
    int result, shapes_reset = 0;
    /* A build stops at the first thing it has no room for, so each one can
     * find another. Payload storage grows to what was asked for. A full shape
     * atlas is emptied once: earlier quads still refer to the old cells, and
     * a frame whose own shapes fill an empty atlas does not fit. */
    for (;;) {
        batch->shape_atlas_full = 0;
        result = build_frame(batch, tree, width, height, glyphs, vectors);
        if (!result) break;
        if (batch->custom_payload_wanted) {
            if (Focal_LayerGL_growFrame(batch)) break;
        } else if (batch->shape_atlas_full && !shapes_reset) {
            reset_shapes(batch);
            shapes_reset = 1;
        } else break;
    }
    return result;
}

static void hide_quad(struct Focal_LayerGLVertex *v)
{
    v[1].x = v[2].x = v[3].x = v[0].x;
    v[1].y = v[2].y = v[3].y = v[0].y;
}

/* An unresolved image slice was cut in screen coordinates. Crop it to the
 * artwork and read the interpolated mask and atlas coordinates at the cut. */
static __attribute__((noinline)) void resolve_split_image(struct Focal_LayerGLVertex *v,
                                                          const int crop[4], const int uv[4])
{
    const int left = maximum(v[0].x, minimum(crop[0], crop[2]));
    const int top = maximum(v[0].y, minimum(crop[1], crop[3]));
    const int right = minimum(v[2].x, maximum(crop[0], crop[2]));
    const int bottom = minimum(v[2].y, maximum(crop[1], crop[3]));
    if (right <= left || bottom <= top) {
        hide_quad(v);
        return;
    }
    const int x[] = {left, right}, y[] = {top, bottom};
    short u[2], tex_v[2];
    float above[2], below[2], fy[2];
    for (unsigned int i = 0; i < 2; ++i) {
        const float fx = (float)(x[i] - v[0].x) / (v[2].x - v[0].x);
        fy[i] = (float)(y[i] - v[0].y) / (v[2].y - v[0].y);
        above[i] = v[0].rgba[3] + fx * (v[1].rgba[3] - v[0].rgba[3]);
        below[i] = v[3].rgba[3] + fx * (v[2].rgba[3] - v[3].rgba[3]);
        u[i] = (short)rounded(uv[0] + (uv[2] - uv[0]) * (float)(x[i] - crop[0]) / (crop[2] - crop[0]));
        tex_v[i] = (short)rounded(uv[1] + (uv[3] - uv[1]) * (float)(y[i] - crop[1]) / (crop[3] - crop[1]));
    }
    for (unsigned int i = 0; i < 4; ++i) {
        const unsigned int col = i == 1 || i == 2, row = i / 2;
        v[i].x = (short)x[col];
        v[i].y = (short)y[row];
        v[i].u = u[col];
        v[i].v = tex_v[row];
        v[i].rgba[3] = (unsigned char)rounded(above[col] + (below[col] - above[col]) * fy[row]);
    }
}

int Focal_LayerGL_resolveImages(struct Focal_LayerGL *batch,
                                const struct x70_vector_atlases *atlases)
{
    int missing = 0;
    for (unsigned int i = 0; i < batch->image_count; ++i) {
        unsigned int texture;
        const struct x70_vector *vector = x70_vector_atlases_find_painted(atlases,
            batch->images[i].id, batch->images[i].height, batch->images[i].width,
            batch->images[i].paint_set, &texture);
        struct Focal_LayerGLVertex *v = &batch->vertices[batch->images[i].quad * 4];
        if (!vector) {
            /* Not prepared yet: the image draws nothing this frame. */
            for (unsigned int j = 0; j < batch->images[i].count; ++j) hide_quad(v + j * 4);
            note_blank(batch, batch->images[i].layer);
            ++missing;
            continue;
        }
        const short *box = batch->images[i].box;
        const float width = box[2] - box[0], height = box[3] - box[1];
        int crop[] = {box[0], box[1], box[2], box[3]};
        if (vector->canvas_w && vector->canvas_h) {
            crop[0] = rounded(box[0] + width * vector->origin_x / vector->canvas_w);
            crop[2] = rounded(box[0] + width * (vector->origin_x + vector->w) / vector->canvas_w);
            crop[1] = rounded(box[1] + height * vector->origin_y / vector->canvas_h);
            crop[3] = rounded(box[1] + height * (vector->origin_y + vector->h) / vector->canvas_h);
        }
        int top_row, bottom_row;
        cell_rows(atlases, texture, vector, &top_row, &bottom_row);
        if (batch->images[i].split) {
            const int uv[] = {vector->x, top_row, vector->x + vector->w, bottom_row};
            for (unsigned int j = 0; j < batch->images[i].count; ++j)
                resolve_split_image(v + j * 4, crop, uv);
        } else {
            v[0].x = v[3].x = (short)crop[0]; v[1].x = v[2].x = (short)crop[2];
            v[0].y = v[1].y = (short)crop[1]; v[2].y = v[3].y = (short)crop[3];
            v[0].u = v[3].u = vector->x; v[1].u = v[2].u = vector->x + vector->w;
            v[0].v = v[1].v = (short)top_row; v[2].v = v[3].v = (short)bottom_row;
        }
        batch->spans[batch->images[i].span].texture = FOCAL_LAYER_GL_VECTOR_TEXTURE + texture;
    }
    return missing;
}
