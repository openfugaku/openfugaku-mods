#include "x70mod.h"
#include "api.h"
#include "include/x70_vectors.h"
#include "atlas_copy.h"
#include "x70_egl.h"
#include "x70_gles.h"
#include "x70_lifetime.h"
#include "graphics/openvg/vglib/render_state.h"
#include "graphics/openvg/vglib/vglib_gradient_input.h"
#include "graphics/openvg/vglib/vglib_shapes.h"
#include "graphics/openvg/core/vgc_state.h"

#define X70_VECTORS_RGBA 0x1908
#define X70_VECTORS_TEXTURE_BINDING 0x8069
#define X70_VECTORS_TEXTURE_MIN_FILTER 0x2801
#define X70_VECTORS_TEXTURE_MAG_FILTER 0x2800
#define X70_VECTORS_TEXTURE_WRAP_S 0x2802
#define X70_VECTORS_TEXTURE_WRAP_T 0x2803
#define X70_VECTORS_VECTOR_KIND 1
#define X70_VECTORS_GRADIENT_KIND 2
#define X70_VECTORS_EGL_DRAW 0x3059
#define X70_VECTORS_EGL_READ 0x305a
#define X70_VECTORS_EGL_OPENVG_API 0x30a1
#define X70_VECTORS_EGL_OPENGL_ES_API 0x30a0
#define X70_VECTORS_EGL_WIDTH 0x3057
#define X70_VECTORS_EGL_HEIGHT 0x3056
#define X70_VECTORS_SOLID_PAINT 0x1b00
#define X70_VECTORS_STOCK_UNITS 640u
#define X70_VECTORS_LCD_WIDTH 720u

struct x70_vectors_binding {
    unsigned int api, display;
    void *draw, *read, *context;
};

/* Scissor rectangles saved around atlas work. OpenVG's default is none, and
 * vgGetiv(VG_SCISSOR_RECTS) with more values than are set is an
 * ILLEGAL_ARGUMENT error. */
#define X70_VECTORS_SCISSOR_RECTS 8
struct x70_vectors_vg_state {
    int quality, matrix_mode, blend_mode, fill_rule, clip_enabled, mask_enabled;
    int color_transform_enabled, stroke_cap, stroke_join;
    /* VG_SCISSOR_RECTS: four integers per rectangle, scissor_count of them. */
    int scissor_rectangles[4 * X70_VECTORS_SCISSOR_RECTS], scissor_count;
    float clear_color[4], stroke_width, miter_limit, dash_phase;
    float color_transform[8], dash_pattern[32];
    float path_matrix[9], selected_matrix[9];
    int dash_count;
    unsigned int fill_paint, stroke_paint;
};

int x70_vectors_measure(unsigned int id, unsigned int height,
                        unsigned int *width_out)
{
    unsigned int native_width, native_height;
    unsigned int scaled_width;
    unsigned int kind;

    /* The resident getters also own registered catalog entries after stock's
     * last bitmap (for example, added film simulations). They validate IDs. */
    if (!width_out || !height || height > X70_VECTORS_MAX_SIZE) return -1;
    kind = ov48b_bitmap_kind(id);
    if (kind != X70_VECTORS_VECTOR_KIND &&
        kind != X70_VECTORS_GRADIENT_KIND) return -1;
    native_width = ov48b_bitmap_width(id);
    native_height = ov48b_bitmap_height(id);
    if (!native_width || !native_height) return -1;
    /* Stock lays the overlay out 640 units wide and stretches every object
     * to the 720-pixel LCD (ov48b_transform_geometry): its artwork shows
     * 9/8 as wide as the catalog size, at the catalog height. */
    scaled_width = (native_width * height * X70_VECTORS_LCD_WIDTH +
                    native_height * X70_VECTORS_STOCK_UNITS / 2u) /
                   (native_height * X70_VECTORS_STOCK_UNITS);
    if (!scaled_width || scaled_width > X70_VECTORS_MAX_SIZE) return -1;
    *width_out = scaled_width;
    return 0;
}

static void save_binding(struct x70_vectors_binding *binding)
{
    binding->api = egl_query_api();
    binding->display = egl_get_current_display_handle();
    binding->context = (void *)(unsigned int)egl_query_current_backend_value();
    binding->draw = egl_get_current_surface_handle(X70_VECTORS_EGL_DRAW);
    binding->read = egl_get_current_surface_handle(X70_VECTORS_EGL_READ);
}

static int restore_binding(const struct x70_vectors_binding *binding)
{
    if (!egl_bind_client_api((int)binding->api)) return -1;
    if (binding->display && !egl_make_current(binding->display, binding->draw,
                                               binding->read, binding->context))
        return -1;
    return 0;
}

static int ensure_texture(struct x70_vectors *v, unsigned int page)
{
    unsigned int texture = 0;
    unsigned int *cached;
    int binding = 0;
    unsigned int error;
    unsigned int format = v->format == X70_VECTORS_ALPHA8 ? GL_ALPHA : X70_VECTORS_RGBA;

    if (page >= v->page_limit) return -1;
    cached = &v->textures[page];
    gles_get_integer(X70_VECTORS_TEXTURE_BINDING, &binding);
    if (gles_get_current_error()) return -1;
    if (!*cached) {
        gles_gen_textures(1, &texture);
        if (!texture) return -1;
        *cached = texture;
    }
    gles_bind_texture(GL_TEXTURE_2D, *cached);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D,
        X70_VECTORS_TEXTURE_MIN_FILTER, GL_LINEAR);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D,
        X70_VECTORS_TEXTURE_MAG_FILTER, GL_LINEAR);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D,
        X70_VECTORS_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D,
        X70_VECTORS_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (texture) {
        gles_tex_image2d(GL_TEXTURE_2D, 0, format,
            (int)v->page_size, (int)v->page_size, 0,
            format,
            v->format == X70_VECTORS_RGBA4 ? 0x8033 : GL_UNSIGNED_BYTE, 0);
    }
    error = gles_get_current_error();
    gles_bind_texture(GL_TEXTURE_2D, (unsigned int)binding);
    if (error && texture) {
        gles_delete_textures(1, cached);
        *cached = 0;
        gles_get_current_error();
        return X70_VECTORS_PAGE_UNAVAILABLE;
    }
    return error ? -1 : 0;
}

/* eglChooseConfig sorts larger color channels first even when the requested
 * minima are four bits. Inspect every match instead of accepting RGBA8888. */
int x70_vectors_compact_configuration(unsigned int display, void **out)
{
    const int attributes[] = {
        EGL_SURFACE_TYPE, 1, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT,
        EGL_RED_SIZE, 4, EGL_GREEN_SIZE, 4, EGL_BLUE_SIZE, 4, EGL_ALPHA_SIZE, 4,
        EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0, EGL_NONE
    };
    struct egl_configuration *configurations[48];
    int count = 0, i;
    if (!egl_choose_configurations(display, attributes, configurations, 48, &count)) return -1;
    for (i = 0; i < count; ++i) {
        int bits = 0, alpha = 0, depth = 0, stencil = 0;
        if (egl_query_configuration(display, configurations[i], 0x3020, &bits) && bits == 16 &&
            egl_query_configuration(display, configurations[i], EGL_ALPHA_SIZE, &alpha) && alpha == 4 &&
            egl_query_configuration(display, configurations[i], EGL_DEPTH_SIZE, &depth) && !depth &&
            egl_query_configuration(display, configurations[i], EGL_STENCIL_SIZE, &stencil) && !stencil) {
            *out = configurations[i];
            return 0;
        }
    }
    return -1;
}

static int ensure_surface(struct x70_vectors *v, unsigned int display)
{
    const int attributes[] = {
        X70_VECTORS_EGL_WIDTH, (int)v->page_size,
        X70_VECTORS_EGL_HEIGHT, (int)v->page_size,
        EGL_NONE
    };
    void *configuration = (void *)(unsigned int)render_state.egl_configuration;
    if (v->surface) return 0;
    if (!render_state.egl_configuration) return -1;
    if (v->format == X70_VECTORS_RGBA4 &&
        x70_vectors_compact_configuration(display, &configuration)) return -1;
    v->surface = egl_create_pbuffer_surface(display,
        configuration, attributes);
    return v->surface ? 0 : -1;
}

static int save_vg_state(struct x70_vectors_vg_state *saved)
{
    saved->quality = vgc_get_integer(0x1103);
    saved->matrix_mode = vgc_get_integer(0x1100);
    saved->blend_mode = vgc_get_integer(0x1104);
    saved->fill_rule = vgc_get_integer(0x1101);
    saved->clip_enabled = vgc_get_integer(0x1131);
    saved->mask_enabled = vgc_get_integer(0x1130);
    saved->color_transform_enabled = vgc_get_integer(0x1170);
    saved->stroke_cap = vgc_get_integer(0x1111);
    saved->stroke_join = vgc_get_integer(0x1112);
    /* Native screens set none or several rectangles: save as many as are set.
     * Asking for four while none were set failed the whole save with
     * ILLEGAL_ARGUMENT, so every atlas render failed until a screen set one. */
    saved->scissor_count = vgc_get_vector_size(0x1106);
    if (saved->scissor_count < 0 || saved->scissor_count > (int)(sizeof saved->scissor_rectangles / sizeof saved->scissor_rectangles[0]))
        return -1;
    if (saved->scissor_count)
        vgc_get_integer_vector(0x1106, saved->scissor_count, saved->scissor_rectangles);
    vgc_get_float_vector(0x1121, 4, saved->clear_color);
    saved->stroke_width = vgc_get_float(0x1110);
    saved->miter_limit = vgc_get_float(0x1113);
    saved->dash_phase = vgc_get_float(0x1115);
    vgc_get_float_vector(0x1171, 8, saved->color_transform);
    saved->dash_count = vgc_get_vector_size(0x1114);
    if (saved->dash_count < 0 || saved->dash_count > 32) return -1;
    if (saved->dash_count)
        vgc_get_float_vector(0x1114, saved->dash_count, saved->dash_pattern);
    saved->fill_paint = vgc_get_paint(2);
    saved->stroke_paint = vgc_get_paint(1);
    vgc_set_integer(0x1100, 0x1400);
    vgc_client_get_matrix(saved->path_matrix);
    vgc_set_integer(0x1100, saved->matrix_mode);
    vgc_client_get_matrix(saved->selected_matrix);
    return vgc_get_error() ? -1 : 0;
}

static void restore_vg_state(const struct x70_vectors_vg_state *saved)
{
    vgc_set_integer_vector(0x1106, saved->scissor_count, saved->scissor_rectangles);
    vgc_set_integer(0x1131, saved->clip_enabled);
    vgc_set_integer(0x1130, saved->mask_enabled);
    vgc_set_integer(0x1104, saved->blend_mode);
    vgc_set_integer(0x1101, saved->fill_rule);
    vgc_set_float_vector(0x1171, 8, saved->color_transform);
    vgc_set_integer(0x1170, saved->color_transform_enabled);
    vgc_set_paint(saved->stroke_paint, 1);
    vgc_set_paint(saved->fill_paint, 2);
    vgc_set_float(0x1110, saved->stroke_width);
    vgc_set_integer(0x1111, saved->stroke_cap);
    vgc_set_integer(0x1112, saved->stroke_join);
    vgc_set_float(0x1113, saved->miter_limit);
    vgc_set_float_vector(0x1114, saved->dash_count, saved->dash_pattern);
    vgc_set_float(0x1115, saved->dash_phase);
    vgc_set_integer(0x1103, saved->quality);
    vgc_set_float_vector(0x1121, 4, saved->clear_color);
    vgc_set_integer(0x1100, 0x1400);
    vgc_client_load_matrix(saved->path_matrix);
    if (saved->matrix_mode != 0x1400) {
        vgc_set_integer(0x1100, saved->matrix_mode);
        vgc_client_load_matrix(saved->selected_matrix);
    }
    vgc_set_integer(0x1100, saved->matrix_mode);
}

static void vector_transform(struct VglibGradientObject *object,
                             const struct VglibGradientFileHeader *header,
                             const struct x70_vector *entry)
{
    float min_x = header->bounds[0] < header->bounds[2] ?
        header->bounds[0] : header->bounds[2];
    float max_x = header->bounds[0] > header->bounds[2] ?
        header->bounds[0] : header->bounds[2];
    float min_y = header->bounds[1] < header->bounds[3] ?
        header->bounds[1] : header->bounds[3];
    float max_y = header->bounds[1] > header->bounds[3] ?
        header->bounds[1] : header->bounds[3];
    float matrix[9];
    /* A cropped cell keeps the canvas's scale and starts at its own origin,
     * so the artwork lands where the whole canvas would have put it. The
     * artwork stays upright in OpenVG's upward y, as stock draws it: edges
     * on a coverage sample then round as stock rounds them. */
    float scale_x = (float)(entry->canvas_w ? entry->canvas_w : entry->w) /
        (max_x - min_x);
    float scale_y = (float)(entry->canvas_h ? entry->canvas_h : entry->h) /
        (max_y - min_y);

    matrix[0] = scale_x;
    matrix[1] = 0.0f;
    matrix[2] = 0.0f;
    matrix[3] = 0.0f;
    matrix[4] = scale_y;
    matrix[5] = 0.0f;
    matrix[6] = (float)entry->x - min_x * scale_x - (float)entry->origin_x;
    matrix[7] = (float)(entry->y + entry->h + entry->origin_y) - max_y * scale_y;
    matrix[8] = 1.0f;
    app_copy_bytes(object->base.matrix_bytes, matrix, sizeof matrix);
    object->base.operations->set_matrix_enabled(&object->base, 1);
    object->base.operations->set_visible(&object->base, 1);
}

static unsigned int path_segment_bytes(
    const struct VglibGradientPathRecord *path)
{
    if (path->segment_count > 508u) return 0;
    return (path->segment_count & ~3u) + 4u;
}

static const unsigned char *path_coordinates(
    const struct VglibGradientPathRecord *path)
{
    const unsigned char *segments = (const unsigned char *)(path + 1);
    return segments + path_segment_bytes(path);
}

static int floor_coordinate(float value)
{
    int whole = (int)value;
    return (float)whole > value ? whole - 1 : whole;
}

static int ceil_coordinate(float value)
{
    int whole = (int)value;
    return (float)whole < value ? whole + 1 : whole;
}

/* Stock exports open with a rectangle over the whole canvas that paints
 * nothing (flags 0): the resource's bounds plate. The paths that paint,
 * their stroke half-widths and one antialias texel are all a cell needs. */
int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                           unsigned int canvas_width, unsigned int canvas_height,
                           unsigned int *left, unsigned int *top,
                           unsigned int *right, unsigned int *bottom)
{
    static const unsigned int antialias_margin = 1;
    const struct VglibGradientFileHeader *header =
        (const void *)ov48b_bitmap_data(id);
    const unsigned char *cursor;
    unsigned int i, j, kind = ov48b_bitmap_kind(id);
    float min_x, max_x, min_y, max_y, scale_x, scale_y;
    float ink_min_x = 0, ink_max_x = 0, ink_min_y = 0, ink_max_y = 0;
    int painted = 0, x0, x1, y0, y1;

    if (!left || !top || !right || !bottom || !height || !canvas_width ||
        !canvas_height) return -1;
    if (kind != X70_VECTORS_VECTOR_KIND && kind != X70_VECTORS_GRADIENT_KIND) return -1;
    if (!header || header->magic != ((unsigned int)'G' | ((unsigned int)'V' << 8) |
                                     ((unsigned int)'F' << 16) |
                                     ((unsigned int)'F' << 24))) return -1;
    min_x = header->bounds[0] < header->bounds[2] ?
        header->bounds[0] : header->bounds[2];
    max_x = header->bounds[0] > header->bounds[2] ?
        header->bounds[0] : header->bounds[2];
    min_y = header->bounds[1] < header->bounds[3] ?
        header->bounds[1] : header->bounds[3];
    max_y = header->bounds[1] > header->bounds[3] ?
        header->bounds[1] : header->bounds[3];
    if (max_x <= min_x || max_y <= min_y) return -1;
    cursor = (const unsigned char *)(header + 1);
    for (i = 0; i < header->ramp_count; ++i) {
        unsigned int stops = *(const unsigned int *)cursor;
        if (stops > 64u) return -1;
        cursor += 4u + stops * 20u;
    }
    cursor += header->paint_count * sizeof(struct VglibGradientPaintRecord);
    for (i = 0; i < header->item_count; ++i) {
        const struct VglibGradientPathRecord *path = (const void *)cursor;
        const unsigned char *segments = (const unsigned char *)(path + 1);
        const float *points = (const float *)path_coordinates(path);
        unsigned int coordinate = 0;
        if (!path_segment_bytes(path)) return -1;
        if (path->flags & 3u) {
            float extend = 0;
            if (path->flags & 1u) {
                /* A miter join can reach past half the stroke. */
                float miter = *(const float *)&path->value_second;
                if (!(miter >= 1.0f) || miter > 8.0f) miter = 1.0f;
                extend = path->stroke_width * 0.5f * miter;
                if (extend > 8.0f) extend = 8.0f;
            }
            for (j = 0; j < path->segment_count; ++j) {
                unsigned int pairs = segments[j] == 12u ? 3u :
                    segments[j] == 2u || segments[j] == 4u ? 1u : 0u;
                if (!pairs && segments[j] != 0u) return -1;
                for (; pairs--; coordinate += 2) {
                    float x = points[coordinate], y = points[coordinate + 1];
                    if (!painted) {
                        ink_min_x = ink_max_x = x;
                        ink_min_y = ink_max_y = y;
                        painted = 1;
                    } else {
                        if (x < ink_min_x) ink_min_x = x;
                        if (x > ink_max_x) ink_max_x = x;
                        if (y < ink_min_y) ink_min_y = y;
                        if (y > ink_max_y) ink_max_y = y;
                    }
                }
            }
            ink_min_x -= extend;
            ink_max_x += extend;
            ink_min_y -= extend;
            ink_max_y += extend;
        }
        cursor = (const unsigned char *)path_coordinates(path) + path->coordinate_bytes;
    }
    if (!painted) return -1;
    scale_x = (float)canvas_width / (max_x - min_x);
    scale_y = (float)canvas_height / (max_y - min_y);
    x0 = floor_coordinate((ink_min_x - min_x) * scale_x) - (int)antialias_margin;
    x1 = ceil_coordinate((ink_max_x - min_x) * scale_x) + (int)antialias_margin;
    y0 = floor_coordinate((max_y - ink_max_y) * scale_y) - (int)antialias_margin;
    y1 = ceil_coordinate((max_y - ink_min_y) * scale_y) + (int)antialias_margin;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)canvas_width) x1 = (int)canvas_width;
    if (y1 > (int)canvas_height) y1 = (int)canvas_height;
    if (x1 <= x0 || y1 <= y0) return -1;
    *left = (unsigned int)x0;
    *top = (unsigned int)y0;
    *right = (unsigned int)x1;
    *bottom = (unsigned int)y1;
    return 0;
}

static int rectangle_path_covers_bounds(
    const struct VglibGradientFileHeader *header,
    const struct VglibGradientPathRecord *path)
{
    static const unsigned char rectangle_segments[] = {2, 4, 4, 4, 0};
    const unsigned char *segments = (const unsigned char *)(path + 1);
    const float *points = (const float *)path_coordinates(path);
    float min_x = header->bounds[0] < header->bounds[2] ?
        header->bounds[0] : header->bounds[2];
    float max_x = header->bounds[0] > header->bounds[2] ?
        header->bounds[0] : header->bounds[2];
    float min_y = header->bounds[1] < header->bounds[3] ?
        header->bounds[1] : header->bounds[3];
    float max_y = header->bounds[1] > header->bounds[3] ?
        header->bounds[1] : header->bounds[3];
    unsigned int i, seen = 0;

    if (path->flags != 2 || path->segment_count != sizeof rectangle_segments ||
        path->coordinate_bytes != 8u * sizeof(float)) return 0;
    for (i = 0; i < sizeof rectangle_segments; ++i)
        if (segments[i] != rectangle_segments[i]) return 0;
    for (i = 0; i < 4; ++i) {
        int corner = -1;
        float x = points[i * 2], y = points[i * 2 + 1];
        if (x == min_x && y == min_y) corner = 0;
        else if (x == max_x && y == min_y) corner = 1;
        else if (x == max_x && y == max_y) corner = 2;
        else if (x == min_x && y == max_y) corner = 3;
        if (corner < 0 || (seen & (1u << corner))) return 0;
        seen |= 1u << corner;
    }
    return seen == 15u;
}

static int triangle_path(const struct VglibGradientPathRecord *path)
{
    static const unsigned char triangle_segments[] = {2, 4, 4, 0};
    const unsigned char *segments = (const unsigned char *)(path + 1);
    unsigned int i;

    if (path->flags != 3 || path->segment_count != sizeof triangle_segments ||
        path->coordinate_bytes != 6u * sizeof(float)) return 0;
    for (i = 0; i < sizeof triangle_segments; ++i)
        if (segments[i] != triangle_segments[i]) return 0;
    return 1;
}

/* Stock UI arrows use a white full-bounds plate behind a two-tone triangle.
 * Turn this structural arrow glyph into an alpha mask so Clay's image color
 * determines its foreground and the plate remains transparent. */
static int prepare_stock_arrow_art(const void *resource,
                                   void *scratch,
                                   unsigned int scratch_capacity,
                                   const void **prepared_resource)
{
    const struct VglibGradientFileHeader *header = resource;
    const struct VglibGradientPaintRecord *paints;
    const struct VglibGradientPathRecord *background, *arrow;
    struct VglibGradientFileHeader *copy;
    struct VglibGradientPaintRecord *copy_paints;
    struct VglibGradientPathRecord *copy_background;
    unsigned int size, background_bytes, arrow_bytes;
    unsigned int background_segments, arrow_segments, i;

    if (!header || !scratch || !prepared_resource ||
        header->magic != ((unsigned int)'G' | ((unsigned int)'V' << 8) |
                          ((unsigned int)'F' << 16) |
                          ((unsigned int)'F' << 24)) ||
        header->item_count != 2 || header->paint_count != 3 ||
        header->ramp_count != 0) return 0;

    size = sizeof *header + header->paint_count *
        sizeof(struct VglibGradientPaintRecord);
    if (size > scratch_capacity || sizeof *background >
        scratch_capacity - size) return 0;
    paints = (const void *)(header + 1);
    background = (const void *)(paints + header->paint_count);
    background_segments = path_segment_bytes(background);
    if (!background_segments || background->coordinate_bytes > scratch_capacity ||
        sizeof *background + background_segments > scratch_capacity -
            background->coordinate_bytes) return 0;
    background_bytes = sizeof *background + background_segments +
        background->coordinate_bytes;
    if (background_bytes > scratch_capacity - size || sizeof *arrow >
        scratch_capacity - size - background_bytes) return 0;
    arrow = (const void *)((const unsigned char *)background + background_bytes);
    arrow_segments = path_segment_bytes(arrow);
    if (!arrow_segments || arrow->coordinate_bytes > scratch_capacity ||
        sizeof *arrow + arrow_segments > scratch_capacity -
            arrow->coordinate_bytes) return 0;
    arrow_bytes = sizeof *arrow + arrow_segments + arrow->coordinate_bytes;
    if (arrow_bytes > scratch_capacity - size - background_bytes ||
        !rectangle_path_covers_bounds(header, background) ||
        !triangle_path(arrow) || background->second_paint >= header->paint_count ||
        arrow->first_paint >= header->paint_count ||
        arrow->second_paint >= header->paint_count) return 0;

    for (i = 0; i < header->paint_count; ++i) {
        const struct VglibGradientPaintRecord *paint = &paints[i];
        if (paint->type != X70_VECTORS_SOLID_PAINT ||
            paint->parameters[3] != 1.0f) return 0;
    }
    {
        const struct VglibGradientPaintRecord *plate =
            &paints[background->second_paint];
        if (plate->parameters[0] != 1.0f || plate->parameters[1] != 1.0f ||
            plate->parameters[2] != 1.0f) return 0;
    }

    app_copy_bytes(scratch, resource,
                   size + background_bytes + arrow_bytes);
    copy = scratch;
    copy_paints = (void *)(copy + 1);
    copy_background = (void *)(copy_paints + copy->paint_count);
    copy_background->flags = 0;
    for (i = 0; i < copy->paint_count; ++i) {
        copy_paints[i].parameters[0] = 1.0f;
        copy_paints[i].parameters[1] = 1.0f;
        copy_paints[i].parameters[2] = 1.0f;
    }
    *prepared_resource = copy;
    return 1;
}

int x70_vectors_stock_draw_with(const struct x70_vector *entries,
                                unsigned int count, unsigned int page,
                                x70_vectors_stock_prepare_fn prepare)
{
    unsigned char scratch[512];
    unsigned int i;

    for (i = 0; i < count; ++i) {
        struct VglibGradientObject object;
        struct VglibGradientRequest request = {0};
        unsigned short *data;
        const struct VglibGradientFileHeader *header;
        const void *prepared_resource;
        const struct x70_vector_paints *paints = 0;
        if (entries[i].page != page) continue;
        data = ov48b_bitmap_data(entries[i].id);
        header = (const void *)data;
        if (!data) return -1;
        prepared_resource = header;
        if (prepare && prepare(&entries[i], &prepared_resource, &paints)) return -1;
        if (prepared_resource == header && !paints)
            (void)prepare_stock_arrow_art(header, scratch,
                                          sizeof scratch, &prepared_resource);
        if (!prepared_resource) return -1;
        request.data = prepared_resource;
        /* Stock's gradient mapper replaces a solid paint whose color exactly
         * equals a placeholder, where vglib sets each paint. */
        if (paints) {
            x70_vectors_paint_mapping(paints, (float *)request.parameters);
            request.parameter = 2;
        }
        if (vglib_gradient_initialize(&object, &request)) return -1;
        vector_transform(&object, header, &entries[i]);
        if (vglib_gradient_draw(&object) != 1) {
            vglib_gradient_release_forward(&object);
            return -1;
        }
        vglib_gradient_release_forward(&object);
    }
    return vgc_get_error() ? -1 : 0;
}

int x70_vectors_stock_draw(const struct x70_vector *entries,
                           unsigned int count, unsigned int page)
{
    return x70_vectors_stock_draw_with(entries, count, page, 0);
}

/* Stock API wrapper 0xb97bb0 provides Gaussian image filtering. Its alpha
 * channel is independent of the source colors. Whiten the downloaded mask so
 * the normal GL image tint supplies its color and opacity exactly once. */
static int draw_shadow_page(const struct x70_vector *entries, unsigned int count,
                            unsigned int page, x70_vectors_draw_fn draw,
                            unsigned char **pixels)
{
    static const float transparent[4] = {0,0,0,0};
    float fill[4];
    int linear = vgc_get_integer(0x1150), premultiplied = vgc_get_integer(0x1151);
    int channels = vgc_get_integer(0x1152), result = -1;
    unsigned int i, source_image = 0, mask_image = 0, cropped = 0;
    vgc_get_float_vector(0x1120, 4, fill);
    vgc_set_float_vector(0x1120, 4, transparent);
    vgc_set_integer(0x1150, 0);
    vgc_set_integer(0x1152, 15);
    for (i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        struct x70_vector source = *entry;
        unsigned int pad = (x70_vectors_shadow_padding(entry->id) + 1u) / 2u;
        float radius = x70_vectors_shadow_radius(entry->id) * 0.5f;
        unsigned int x, y, left = entry->w, top = entry->h, right = 0, bottom = 0;
        unsigned int stride = (entry->w + 2u) * 4u;
        unsigned char *rgba;
        if (entry->page != page) continue;
        source.id = x70_vectors_shadow_source(entry->id);
        if (!source.id || !pad || source.w <= 2u * pad || source.h <= 2u * pad) goto done;
        source.x += pad; source.y += pad; source.w -= 2u * pad; source.h -= 2u * pad;
        source.height = source.h;
        if (draw(&source, 1, page)) goto done;
        vgc_client_finish();
        source_image = vgc_create_image(1, entry->w, entry->h, 4);
        if (!source_image) goto done;
        vgc_get_pixels(source_image, 0, 0, entry->x, entry->y, entry->w, entry->h);
        pixels[i] = x70_calloc((entry->w + 2u) * (entry->h + 2u), 4);
        if (!pixels[i]) goto done;
        rgba = pixels[i] + stride + 4u;
        /* VG_sABGR_8888 stores RGBA bytes on this little-endian target,
         * matching GL_RGBA/GL_UNSIGNED_BYTE without a channel swizzle. */
        vgc_get_image_subdata(source_image, rgba, stride, 0xc1,
            0, 0, entry->w, entry->h);
        if (vgc_get_error()) goto done;
        for (y = 0; y < entry->h; ++y) for (x = 0; x < entry->w; ++x) {
            if (!rgba[y * stride + x * 4u + 3u]) continue;
            if (x < left) left = x;
            if (y < top) top = y;
            if (x + 1u > right) right = x + 1u;
            if (y + 1u > bottom) bottom = y + 1u;
        }
        if (left == entry->w) {
            vgc_destroy_image((int)source_image); source_image = 0;
            continue;
        }
        /* Filtering transparent margins costs stock software convolution
         * time. Crop only beyond its complete Gaussian support: the result
         * has exactly the same coverage as filtering the whole allocation. */
        left = left > pad ? left - pad : 0;
        top = top > pad ? top - pad : 0;
        right = right + pad < entry->w ? right + pad : entry->w;
        bottom = bottom + pad < entry->h ? bottom + pad : entry->h;
        cropped = vgc_child_image(source_image, left, top, right - left, bottom - top);
        mask_image = vgc_create_image(1, right - left, bottom - top, 4);
        if (!cropped || !mask_image) goto done;
        vgc_set_integer(0x1151, 1);
        vgc_gaussian_blur(mask_image, cropped, (float)radius, (float)radius, 0x1d00);
        vgc_get_image_subdata(mask_image, rgba + top * stride + left * 4u,
            stride, 0xc1, 0, 0, right - left, bottom - top);
        for (y = 0; y < entry->h; ++y) for (x = 0; x < entry->w; ++x) {
            unsigned char *pixel = rgba + y * stride + x * 4u;
            pixel[0] = pixel[1] = pixel[2] = 255;
        }
        vgc_destroy_image((int)cropped); cropped = 0;
        vgc_destroy_image((int)mask_image); mask_image = 0;
        vgc_destroy_image((int)source_image); source_image = 0;
        if (vgc_get_error()) goto done;
    }
    result = 0;
done:
    if (cropped) vgc_destroy_image((int)cropped);
    if (mask_image) vgc_destroy_image((int)mask_image);
    if (source_image) vgc_destroy_image((int)source_image);
    vgc_set_float_vector(0x1120, 4, fill);
    vgc_set_integer(0x1150, linear);
    vgc_set_integer(0x1151, premultiplied);
    vgc_set_integer(0x1152, channels);
    return vgc_get_error() ? -1 : result;
}

static int draw_openvg_page(const struct x70_vector *entries,
                            unsigned int count, unsigned int page,
                            unsigned int page_size,
                            x70_vectors_draw_fn draw, unsigned char **pixels)
{
    struct x70_vectors_vg_state saved;
    struct vgc_context *backend = gles_device_get_backend_object();
    static const float transparent[4] = {0, 0, 0, 0};
    int result;

    if (!backend || save_vg_state(&saved)) return -1;
    /* An atlas is independent of the native screen that last used VG.
     * Editors can leave clipping, masking and palette transforms enabled. */
    vgc_set_integer(0x1131, 0);
    vgc_set_integer(0x1130, 0);
    vgc_set_integer(0x1170, 0);
    vgc_set_float_vector(0x1121, 4, transparent);
    vgc_set_integer(0x1103, 0x1202);
    vgc_clear_surface_rectangle(backend, 0, 0,
        page_size, page_size);
    result = pixels ? draw_shadow_page(entries, count, page, draw, pixels) : draw(entries, count, page);
    /* Finish atlas work before reinstalling the native screen's masks. */
    vgc_client_finish();
    restore_vg_state(&saved);
    if (vgc_get_error()) result = -1;
    return result;
}

static void copy_cell_region(unsigned int x, unsigned int y, unsigned int width, unsigned int height)
{
    gles_copy_tex_sub_image2d(GL_TEXTURE_2D, 0, (int)x, (int)y,
                              (int)x, (int)y, (int)width, (int)height);
}

static int render_page(struct x70_vectors *v,
                       const struct x70_vector *entries,
                       unsigned int count, unsigned int page,
                       const struct x70_vectors_binding *binding,
                       x70_vectors_draw_fn draw, int shadow)
{
    unsigned int i, error;
    unsigned char *pixels[X70_VECTORS_MAX] = {0};
    int previous_texture = 0;
    int result = -1;
    int vg_bound = 0, shared_gl_bound = 0, texture;

    if ((texture = ensure_texture(v, page))) return texture;
    gles_get_integer(X70_VECTORS_TEXTURE_BINDING, &previous_texture);
    if (gles_get_current_error()) goto restore_original;
    gles_finish();
    if (gles_get_current_error()) goto restore_original;

    if (!egl_make_current(binding->display, 0, 0, 0)) goto restore_original;
    if (!egl_bind_client_api(X70_VECTORS_EGL_OPENVG_API))
        goto restore_original;
    if (!egl_make_current((unsigned int)render_state.egl_display,
            v->surface, v->surface,
            (void *)(unsigned int)render_state.egl_context))
        goto restore_original;
    vg_bound = 1;
    if (draw_openvg_page(entries, count, page, v->page_size, draw, shadow ? pixels : 0))
        goto restore_original;

    if (!egl_make_current(binding->display, 0, 0, 0)) goto restore_original;
    vg_bound = 0;
    if (!egl_bind_client_api(X70_VECTORS_EGL_OPENGL_ES_API))
        goto restore_original;
    if (!egl_make_current(binding->display, v->surface, v->surface,
                          binding->context)) goto restore_original;
    shared_gl_bound = 1;

    gles_bind_texture(GL_TEXTURE_2D, v->textures[page]);
    for (i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        unsigned int copy_x = (unsigned int)entry->x - 1u;
        unsigned int copy_y = (unsigned int)entry->y - 1u;
        unsigned int copy_width = (unsigned int)entry->w + 2u;
        unsigned int copy_height = (unsigned int)entry->h + 2u;
        if (entry->page != page) continue;
        if (shadow) {
            if (!pixels[i]) goto restore_original;
            unsigned int format = X70_VECTORS_RGBA;
            int alignment = 4;
            if (v->format == X70_VECTORS_ALPHA8) {
                /* Compact the silhouette in place, before GLES consumes it. */
                for (unsigned int pixel = 0; pixel < copy_width * copy_height; ++pixel)
                    pixels[i][pixel] = pixels[i][pixel * 4u + 3u];
                format = GL_ALPHA;
                gles_get_integer(GL_UNPACK_ALIGNMENT, &alignment);
                gles_pixel_store(GL_UNPACK_ALIGNMENT, 1);
            }
            gles_tex_sub_image2d(GL_TEXTURE_2D, 0, (int)copy_x, (int)copy_y,
                (int)copy_width, (int)copy_height, format, GL_UNSIGNED_BYTE, pixels[i]);
            if (v->format == X70_VECTORS_ALPHA8)
                gles_pixel_store(GL_UNPACK_ALIGNMENT, alignment);
        } else {
            copy_atlas_cell(copy_x, copy_y, copy_width, copy_height, copy_cell_region);
        }
    }
    gles_finish();
    error = gles_get_current_error();
    gles_bind_texture(GL_TEXTURE_2D, (unsigned int)previous_texture);
    if (gles_get_current_error()) error = 1;
    if (!error) result = 0;

restore_original:
    if (vg_bound) {
        (void)egl_make_current((unsigned int)render_state.egl_display,
                               0, 0, 0);
        (void)egl_bind_client_api(X70_VECTORS_EGL_OPENGL_ES_API);
    }
    if (shared_gl_bound) {
        (void)egl_make_current(binding->display, 0, 0, 0);
    }
    if (restore_binding(binding)) result = -1;
    for (i = 0; i < count; ++i) x70_free(pixels[i]);
    return result;
}

static int render_with(struct x70_vectors *v,
                        const struct x70_vector *entries,
                        unsigned int count, x70_vectors_draw_fn draw, int shadow)
{
    struct x70_vectors_binding binding;
    unsigned int page, i;

    if (!v || !entries || !count || !draw) return -1;
    v->rows_bottom_up = 1;
    save_binding(&binding);
    if (binding.api != X70_VECTORS_EGL_OPENGL_ES_API || !binding.display ||
        !binding.context || !binding.draw || !binding.read) return -1;
    if (ensure_surface(v, binding.display)) return -1;
    for (page = 0; page < X70_VECTORS_PAGES; ++page) {
        int has_entries = 0;
        int result;
        for (i = 0; i < count; ++i) {
            if (entries[i].page == page) {
                has_entries = 1;
                break;
            }
        }
        if (has_entries && (result = render_page(v, entries, count, page, &binding, draw, shadow)))
            return result;
    }
    return 0;
}

int x70_vectors_render_with(struct x70_vectors *v, const struct x70_vector *entries,
                            unsigned int count, x70_vectors_draw_fn draw)
{ return render_with(v, entries, count, draw, 0); }
int x70_vectors_render_shadow_with(struct x70_vectors *v, const struct x70_vector *entries,
                                   unsigned int count, x70_vectors_draw_fn draw)
{ return render_with(v, entries, count, draw, 1); }

void x70_vectors_render_destroy(struct x70_vectors *v)
{
    struct x70_vectors_binding binding;
    unsigned int display, i, has_textures = 0;

    if (!v) return;
    save_binding(&binding);
    for (i = 0; i < X70_VECTORS_PAGES; ++i)
        if (v->textures[i]) has_textures = 1;
    if (has_textures) {
        gles_delete_textures(X70_VECTORS_PAGES, v->textures);
        gles_finish();
        for (i = 0; i < X70_VECTORS_PAGES; ++i) v->textures[i] = 0;
    }
    if (v->surface) {
        display = (unsigned int)render_state.egl_display;
        if (egl_make_current(display, 0, 0, 0) &&
            egl_bind_client_api(X70_VECTORS_EGL_OPENVG_API) &&
            egl_make_current(display, v->surface, v->surface,
                (void *)(unsigned int)render_state.egl_context) &&
            egl_make_current(display, 0, 0, 0) &&
            egl_bind_client_api(X70_VECTORS_EGL_OPENGL_ES_API) &&
            egl_make_current(binding.display, 0, 0, 0) &&
            egl_destroy_registered_surface(display, v->surface)) {
            v->surface = 0;
        }
    }
    (void)restore_binding(&binding);
}
