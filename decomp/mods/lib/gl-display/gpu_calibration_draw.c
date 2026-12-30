#ifdef FM_GPU_CALIBRATION
#include "fm_gpu_calibration.h"
#include "api.h"
#include "fm_gl_display.h"
#include "x70_gles.h"
#include <stddef.h>
#include <stdint.h>

enum {
    SCREEN_WIDTH = 720,
    SCREEN_HEIGHT = 480,
    SNAPSHOT_WIDTH = 1024,
    SNAPSHOT_HEIGHT = 512,
    LIST_LEFT = 102,
    LIST_TOP = 48,
    LIST_WIDTH = 618,
    LIST_HEIGHT = 432,
    OVERLAY_HEIGHT = 57,
    OVERLAY_TRAVEL = LIST_HEIGHT - OVERLAY_HEIGHT + 1,
    MARKER_LEFT = LIST_LEFT,
    MARKER_TOP = 472,
    MARKER_WIDTH = 16,
    MARKER_HEIGHT = SCREEN_HEIGHT - MARKER_TOP,
    MARKER_PIXELS = MARKER_WIDTH * MARKER_HEIGHT,
    MAX_STRIPS = 32,
    MAX_QUADS = MAX_STRIPS + 1,
    MAX_VERTICES = MAX_QUADS * 4,
    UPLOAD_WIDTH = 64,
    UPLOAD_HEIGHT = 64,
    PADDING_X = SCREEN_WIDTH,
    PADDING_Y = 0,
    PADDING_NEXT_Y = 64,
};

struct calibration_vertex {
    float x, y, u, v;
    unsigned char rgba[4];
};

struct calibration_color {
    unsigned char r, g, b, a;
};

_Static_assert(sizeof(struct calibration_vertex) == 20,
               "calibration vertices are five 32-bit words");

static unsigned int snapshot_texture;
static unsigned int geometry_buffers[2];
static int texture_filter;
static unsigned char upload_pixels[UPLOAD_WIDTH * UPLOAD_HEIGHT * 4]
    __attribute__((aligned(16)));
static struct calibration_vertex geometry[MAX_VERTICES];

static unsigned int first_index(unsigned int index)
{
    return index * 6u;
}

static struct calibration_color opaque_color(unsigned char red,
                                             unsigned char green,
                                             unsigned char blue)
{
    return (struct calibration_color){red, green, blue, 255};
}

/* The marker carries the low 24 bits of sample->number as RGB. The host can
 * recover it from the one RGBA8 word at (108, 476). */
static struct calibration_color marker_color(unsigned int frame)
{
    return (struct calibration_color){
        (unsigned char)frame,
        (unsigned char)(frame >> 8),
        (unsigned char)(frame >> 16),
        255,
    };
}

static void put_vertex(struct calibration_vertex *vertex, float x, float y,
                       float u, float v, struct calibration_color color)
{
    vertex->x = x;
    vertex->y = y;
    vertex->u = u;
    vertex->v = v;
    vertex->rgba[0] = color.r;
    vertex->rgba[1] = color.g;
    vertex->rgba[2] = color.b;
    vertex->rgba[3] = color.a;
}

static void add_color_quad(unsigned int quad, float left, float top,
                           float width, float height,
                           struct calibration_color top_color,
                           struct calibration_color bottom_color)
{
    struct calibration_vertex *vertex = geometry + quad * 4u;
    float right = left + width;
    float bottom = top + height;
    put_vertex(vertex + 0, left, top, 0, 0, top_color);
    put_vertex(vertex + 1, right, top, 0, 0, top_color);
    put_vertex(vertex + 2, left, bottom, 0, 0, bottom_color);
    put_vertex(vertex + 3, right, bottom, 0, 0, bottom_color);
}

/* Snapshot rows are GL bottom-up. Geometry and source rectangles below use
 * top-left coordinates, so every texture V coordinate is reversed here. */
static void add_textured_quad(unsigned int quad, float left, float top,
                              float width, float height, float source_left,
                              float source_top, float source_width,
                              float source_height,
                              struct calibration_color top_color,
                              struct calibration_color bottom_color)
{
    struct calibration_vertex *vertex = geometry + quad * 4u;
    float right = left + width;
    float bottom = top + height;
    float u0 = source_left / (float)SNAPSHOT_WIDTH;
    float u1 = (source_left + source_width) / (float)SNAPSHOT_WIDTH;
    float v0 = ((float)SCREEN_HEIGHT - (source_top + source_height)) /
               (float)SNAPSHOT_HEIGHT;
    float v1 = ((float)SCREEN_HEIGHT - source_top) / (float)SNAPSHOT_HEIGHT;
    put_vertex(vertex + 0, left, top, u0, v1, top_color);
    put_vertex(vertex + 1, right, top, u1, v1, top_color);
    put_vertex(vertex + 2, left, bottom, u0, v0, bottom_color);
    put_vertex(vertex + 3, right, bottom, u1, v0, bottom_color);
}

static void reset_draw_state(void)
{
    unsigned int unit;
    gles_viewport(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    gles_disable(GL_BLEND);
    gles_disable(GL_DEPTH_TEST);
    gles_disable(GL_CULL_FACE);
    gles_disable(GL_SCISSOR_TEST);
    gles_disable(GL_LIGHTING);
    gles_disable_client_state(GL_VERTEX_ARRAY);
    gles_disable_client_state(GL_NORMAL_ARRAY);
    gles_disable_client_state(GL_COLOR_ARRAY);
    for (unit = 0; unit < 2u; ++unit) {
        gles_active_texture(GL_TEXTURE0 + unit);
        gles_client_active_texture(GL_TEXTURE0 + unit);
        gles_disable(GL_TEXTURE_2D);
        gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    }
    gles_active_texture(GL_TEXTURE0);
    gles_client_active_texture(GL_TEXTURE0);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    gles_matrix_mode(GL_PROJECTION);
    gles_load_identity();
    gles_ortho_float(0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, -1, 1);
    gles_matrix_mode(GL_MODELVIEW);
    gles_load_identity();
    gles_matrix_mode(GL_TEXTURE);
    gles_load_identity();
    gles_matrix_mode(GL_MODELVIEW);
}

static void ensure_filter(int filter)
{
    if (texture_filter == filter) return;
    gles_active_texture(GL_TEXTURE0);
    gles_bind_texture(GL_TEXTURE_2D, snapshot_texture);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    texture_filter = filter;
}

static void begin_buffered_draw(int textured, int filter, int blend)
{
    gles_bind_buffer(GL_ARRAY_BUFFER, geometry_buffers[0]);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, geometry_buffers[1]);
    gles_vertex_pointer(2, GL_FLOAT, sizeof(struct calibration_vertex),
                        (const void *)offsetof(struct calibration_vertex, x));
    gles_color_pointer(4, GL_UNSIGNED_BYTE, sizeof(struct calibration_vertex),
                       (const void *)offsetof(struct calibration_vertex, rgba));
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable_client_state(GL_COLOR_ARRAY);
    if (textured) {
        ensure_filter(filter);
        gles_active_texture(GL_TEXTURE0);
        gles_client_active_texture(GL_TEXTURE0);
        gles_bind_texture(GL_TEXTURE_2D, snapshot_texture);
        gles_enable(GL_TEXTURE_2D);
        gles_tex_coord_pointer(2, GL_FLOAT, sizeof(struct calibration_vertex),
                               (const void *)offsetof(struct calibration_vertex, u));
        gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
    } else {
        gles_active_texture(GL_TEXTURE0);
        gles_client_active_texture(GL_TEXTURE0);
        gles_disable(GL_TEXTURE_2D);
        gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    }
    if (blend) {
        gles_enable(GL_BLEND);
        gles_blend_func_separate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                                 GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        gles_disable(GL_BLEND);
    }
}

static void issue_quads(struct FM_GPU_Sample *sample, unsigned int first,
                        unsigned int count)
{
    gles_draw_elements(GL_TRIANGLES, (int)(count * 6u), GL_UNSIGNED_SHORT,
                       (const void *)(uintptr_t)(first_index(first) * 2u));
    ++sample->draws;
    sample->vertices += count * 4u;
}

static void end_draw_state(void)
{
    gles_disable(GL_BLEND);
    gles_disable_client_state(GL_VERTEX_ARRAY);
    gles_disable_client_state(GL_COLOR_ARRAY);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_disable(GL_TEXTURE_2D);
    gles_active_texture(GL_TEXTURE0);
    gles_client_active_texture(GL_TEXTURE0);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

static void release_objects(void)
{
    if (geometry_buffers[0] || geometry_buffers[1])
        gles_delete_buffers(2, geometry_buffers);
    geometry_buffers[0] = geometry_buffers[1] = 0;
    if (snapshot_texture) gles_delete_textures(1, &snapshot_texture);
    snapshot_texture = 0;
    texture_filter = 0;
}

int FM_GPU_capture(void)
{
    unsigned short indices[MAX_QUADS * 6];
    unsigned int index;
    int gl_error;
    if (snapshot_texture && geometry_buffers[0] && geometry_buffers[1]) return 0;

    (void)gles_get_current_error();
    release_objects();
    for (index = 0; index < MAX_QUADS; ++index) {
        unsigned int at = first_index(index);
        unsigned short base = (unsigned short)(index * 4u);
        indices[at + 0] = base;
        indices[at + 1] = (unsigned short)(base + 1u);
        indices[at + 2] = (unsigned short)(base + 2u);
        indices[at + 3] = (unsigned short)(base + 3u);
        indices[at + 4] = (unsigned short)(base + 2u);
        indices[at + 5] = (unsigned short)(base + 1u);
    }
    for (index = 0; index < sizeof upload_pixels; ++index)
        upload_pixels[index] = (unsigned char)(index * 37u + 11u);

    gles_gen_buffers(2, geometry_buffers);
    if (!geometry_buffers[0] || !geometry_buffers[1]) goto failed;
    gles_bind_buffer(GL_ARRAY_BUFFER, geometry_buffers[0]);
    gles_buffer_data(GL_ARRAY_BUFFER, sizeof geometry, 0, GL_DYNAMIC_DRAW);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, geometry_buffers[1]);
    gles_buffer_data(GL_ELEMENT_ARRAY_BUFFER, sizeof indices, indices, GL_STATIC_DRAW);

    gles_active_texture(GL_TEXTURE0);
    gles_client_active_texture(GL_TEXTURE0);
    gles_gen_textures(1, &snapshot_texture);
    if (!snapshot_texture) goto failed;
    gles_bind_texture(GL_TEXTURE_2D, snapshot_texture);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, 0);
    gles_tex_image2d(GL_TEXTURE_2D, 0, GL_RGBA, SNAPSHOT_WIDTH, SNAPSHOT_HEIGHT,
                     0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    gles_copy_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, 0, 0, 0,
                              SCREEN_WIDTH, SCREEN_HEIGHT);
    gl_error = gles_get_current_error();
    if (gl_error) goto failed;
    gles_finish();
    reset_draw_state();
    texture_filter = GL_NEAREST;
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    return 0;

failed:
    release_objects();
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    return -1;
}

static unsigned int pan_by(unsigned int frame)
{
    unsigned int offset = (5u * (frame + 1u)) % LIST_HEIGHT;
    return offset ? offset : LIST_HEIGHT;
}

static unsigned int overlay_top(unsigned int frame)
{
    return LIST_TOP + (13u * (frame + 1u)) % OVERLAY_TRAVEL;
}

int FM_GPU_paint(struct FM_GPU_Sample *sample)
{
    const struct calibration_color white = opaque_color(255, 255, 255);
    const struct calibration_color flat = opaque_color(42, 128, 206);
    const struct calibration_color blend = {222, 74, 38, 128};
    struct calibration_color marker;
    unsigned int case_id, quads = 0, marker_quad, pan, top, strips, rows;
    unsigned int strip, primary_quads, upload_bytes = 0;
    int textured = 0, filter = GL_NEAREST, blended = 0;
    if (!sample || !snapshot_texture || !geometry_buffers[0] || !geometry_buffers[1])
        return -1;
    if (sample->kind >= FM_GPU_CASES) return -2;
    if (gles_get_current_error()) return -3;

    case_id = sample->kind;
    sample->draws = sample->vertices = 0;
    sample->flat_pixels = sample->texture_pixels = sample->blended_pixels = 0;
    sample->update_bytes = 0;


    switch (case_id) {
    case FM_GPU_MARKER:
        primary_quads = 0;
        break;
    case FM_GPU_PAN:
    case FM_GPU_FINISH:
    case FM_GPU_FLUSH:
    case FM_GPU_OVER:
        pan = pan_by(sample->ordinal);
        add_textured_quad(quads++, LIST_LEFT, LIST_TOP, LIST_WIDTH,
                          LIST_HEIGHT - pan, LIST_LEFT,
                          LIST_TOP + (pan == LIST_HEIGHT ? 0u : pan),
                          LIST_WIDTH, LIST_HEIGHT - pan, white, white);
        add_textured_quad(quads++, LIST_LEFT, LIST_TOP + LIST_HEIGHT - pan,
                          LIST_WIDTH, pan, LIST_LEFT, LIST_TOP,
                          LIST_WIDTH, pan, white, white);
        textured = 1;
        primary_quads = 2;
        sample->texture_pixels += LIST_WIDTH * LIST_HEIGHT;
        if (case_id == FM_GPU_OVER) {
            add_color_quad(quads++, LIST_LEFT, overlay_top(sample->ordinal),
                           LIST_WIDTH, OVERLAY_HEIGHT,
                           (struct calibration_color){220, 80, 40, 48},
                           (struct calibration_color){220, 80, 40, 224});
            sample->flat_pixels += LIST_WIDTH * OVERLAY_HEIGHT;
            sample->blended_pixels += LIST_WIDTH * OVERLAY_HEIGHT;
        }
        break;
    case FM_GPU_FLAT_SMALL:
    case FM_GPU_FLAT_HALF:
    case FM_GPU_FLAT_FULL:
    case FM_GPU_BLEND_SMALL:
    case FM_GPU_BLEND_HALF:
    case FM_GPU_BLEND_FULL:
        rows = case_id == FM_GPU_FLAT_SMALL || case_id == FM_GPU_BLEND_SMALL ? 64u :
               (case_id == FM_GPU_FLAT_HALF || case_id == FM_GPU_BLEND_HALF ? 240u : 480u);
        blended = case_id >= FM_GPU_BLEND_SMALL && case_id <= FM_GPU_BLEND_FULL;
        add_color_quad(quads++, 0, 0, SCREEN_WIDTH, rows,
                       blended ? blend : flat, blended ? blend : flat);
        primary_quads = 1;
        if (blended) sample->blended_pixels += SCREEN_WIDTH * rows;
        sample->flat_pixels += SCREEN_WIDTH * rows;
        break;
    case FM_GPU_TEX_SMALL:
    case FM_GPU_TEX_HALF:
    case FM_GPU_TEX_FULL:
        rows = case_id == FM_GPU_TEX_SMALL ? 64u :
               (case_id == FM_GPU_TEX_HALF ? 240u : 480u);
        add_textured_quad(quads++, 0, 0, SCREEN_WIDTH, rows, 0, 0,
                          SCREEN_WIDTH, rows, white, white);
        textured = 1;
        primary_quads = 1;
        sample->texture_pixels += SCREEN_WIDTH * rows;
        break;
    case FM_GPU_LINEAR:
    case FM_GPU_TEX_BLEND:
    case FM_GPU_DOUBLE:
        textured = 1;
        filter = case_id == FM_GPU_LINEAR ? GL_LINEAR : GL_NEAREST;
        blended = case_id != FM_GPU_LINEAR;
        primary_quads = case_id == FM_GPU_DOUBLE ? 2u : 1u;
        for (strip = 0; strip < primary_quads; ++strip) {
            struct calibration_color tint = white;
            if (blended) tint.a = 128;
            add_textured_quad(quads++, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0,
                              SCREEN_WIDTH, SCREEN_HEIGHT, tint, tint);
        }
        sample->texture_pixels += primary_quads * SCREEN_WIDTH * SCREEN_HEIGHT;
        if (blended) sample->blended_pixels += primary_quads * SCREEN_WIDTH * SCREEN_HEIGHT;
        break;
    case FM_GPU_MAGNIFY:
        add_textured_quad(quads++, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT,
                          LIST_LEFT, LIST_TOP, 64, 64, white, white);
        textured = 1;
        primary_quads = 1;
        sample->texture_pixels += SCREEN_WIDTH * SCREEN_HEIGHT;
        break;
    case FM_GPU_BATCH_8:
    case FM_GPU_CALLS_8:
    case FM_GPU_BATCH_32:
    case FM_GPU_CALLS_32:
        strips = case_id == FM_GPU_BATCH_8 || case_id == FM_GPU_CALLS_8 ? 8u : 32u;
        rows = 384u / strips;
        for (strip = 0; strip < strips; ++strip) {
            top = strip * rows;
            add_textured_quad(quads++, 0, top, SCREEN_WIDTH, rows, 0, top,
                              SCREEN_WIDTH, rows, white, white);
        }
        textured = 1;
        primary_quads = strips;
        sample->texture_pixels += SCREEN_WIDTH * 384u;
        break;
    case FM_GPU_UPLOAD_8:
    case FM_GPU_UPLOAD_64:
        rows = case_id == FM_GPU_UPLOAD_8 ? 8u : 64u;
        top = rows == 8u ? PADDING_Y : PADDING_NEXT_Y;
        gles_active_texture(GL_TEXTURE0);
        gles_bind_texture(GL_TEXTURE_2D, snapshot_texture);
        gles_tex_sub_image2d(GL_TEXTURE_2D, 0, PADDING_X, top, UPLOAD_WIDTH,
                             rows, GL_RGBA, GL_UNSIGNED_BYTE, upload_pixels);
        upload_bytes = UPLOAD_WIDTH * rows * 4u;
        primary_quads = 0;
        break;
    case FM_GPU_CAPTURE_8:
    case FM_GPU_CAPTURE_64:
        rows = case_id == FM_GPU_CAPTURE_8 ? 8u : 64u;
        top = rows == 8u ? PADDING_Y : PADDING_NEXT_Y;
        gles_active_texture(GL_TEXTURE0);
        gles_bind_texture(GL_TEXTURE_2D, snapshot_texture);
        gles_copy_tex_sub_image2d(GL_TEXTURE_2D, 0, PADDING_X, top, 0, 0,
                                  UPLOAD_WIDTH, rows);
        upload_bytes = UPLOAD_WIDTH * rows * 4u;
        primary_quads = 0;
        break;
    case FM_GPU_COPY_8:
    case FM_GPU_COPY_64:
    case FM_GPU_COPY_240:
    case FM_GPU_COPY_480:
        primary_quads = 0;
        break;
    case FM_GPU_CLEAR:
        gles_clear_color_float(20 / 255.0f, 28 / 255.0f, 36 / 255.0f, 1);
        gles_clear(GL_COLOR_BUFFER_BIT);
        sample->flat_pixels += SCREEN_WIDTH * SCREEN_HEIGHT;
        primary_quads = 0;
        break;
    default:
        return -4;
    }

    marker = marker_color(sample->number);
    marker_quad = quads++;
    add_color_quad(marker_quad, MARKER_LEFT, MARKER_TOP, MARKER_WIDTH,
                   MARKER_HEIGHT, marker, marker);
    sample->flat_pixels += MARKER_PIXELS;

    gles_bind_buffer(GL_ARRAY_BUFFER, geometry_buffers[0]);
    if (FM_GPU_writeGeometry(geometry, quads * 4u * sizeof geometry[0]))
        return -5;
    sample->update_bytes = upload_bytes;

    if (primary_quads) {
        if (case_id == FM_GPU_BATCH_8 || case_id == FM_GPU_BATCH_32) {
            begin_buffered_draw(1, filter, blended);
            issue_quads(sample, 0, primary_quads);
        } else if (case_id == FM_GPU_CALLS_8 || case_id == FM_GPU_CALLS_32) {
            begin_buffered_draw(1, filter, blended);
            for (strip = 0; strip < primary_quads; ++strip)
                issue_quads(sample, strip, 1);
        } else if (case_id == FM_GPU_OVER) {
            begin_buffered_draw(1, filter, 0);
            issue_quads(sample, 0, 2);
            begin_buffered_draw(0, GL_NEAREST, 1);
            issue_quads(sample, 2, 1);
        } else {
            begin_buffered_draw(textured, filter, blended);
            issue_quads(sample, 0, primary_quads);
        }
    }

    begin_buffered_draw(0, GL_NEAREST, 0);
    issue_quads(sample, marker_quad, 1);
    end_draw_state();
    if (case_id == FM_GPU_FINISH) gles_finish();
    if (case_id == FM_GPU_FLUSH) gles_flush();
    return gles_get_current_error() ? -6 : 0;
}

int FM_GPU_restore(void)
{
    const struct calibration_color white = opaque_color(255, 255, 255);
    if (!snapshot_texture) return -7;
    add_textured_quad(0, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0,
                      SCREEN_WIDTH, SCREEN_HEIGHT, white, white);
    begin_buffered_draw(1, GL_NEAREST, 0);
    if (FM_GPU_writeGeometry(geometry, 4u * sizeof geometry[0])) return -8;
    gles_draw_elements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);
    end_draw_state();
    gles_finish();
    return gles_get_current_error() ? -9 : 0;
}

void FM_GPU_release(void)
{
    end_draw_state();
    gles_bind_texture(GL_TEXTURE_2D, 0);
    release_objects();
}
#endif
