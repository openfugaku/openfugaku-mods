/* The image custom drawer: straight-alpha A,B,G,R pixel images, one texture
 * per slot, uploaded when a slot's revision changes and stretched to the
 * element's box (Focal_Image, components/Image.c).
 *
 * A changed image goes up in one call. On EXR II stock's glTexSubImage2D
 * finishes all queued GPU work before it writes a defined texture
 * (gles_upload_texture_subimage), so each call costs a GPU round trip. An
 * image that changes several times a second belongs in a hardware window
 * instead (the screen service's layers): on the X-E2S, stock's live histogram uploaded
 * here stalled the debug USB service (2026-12-16). */
#include "api.h"
#include "custom.h"
#include "focal_layer_gl.h"
#include "quad.h"
#include "x70_gles.h"
#include "x70mod.h"

#include <stdint.h>

#define ROW 1024u

struct texture {
    unsigned int name, revision, width, height, size_x, size_y, fit_pixels;
    const uint32_t *pixels;
};

struct image_fit {
    float box[4];
    short split[4];
};

static int draw_quad(void *context, const struct Focal_LayerGLVertex corners[4])
{
    const struct image_fit *fit = context;
    const struct Focal_LayerGLVertex strip[4] = {corners[0], corners[1], corners[3], corners[2]};
    gles_color_pointer(4, GL_UNSIGNED_BYTE, sizeof strip[0], strip[0].rgba);
    float positions[8];
    if (fit) {
        /* Split in layout coordinates, then project each piece onto the
         * fitted scanout rectangle, including fractional layout edges. */
        const float sx = (fit->box[2] - fit->box[0]) / (fit->split[2] - fit->split[0]);
        const float sy = (fit->box[3] - fit->box[1]) / (fit->split[3] - fit->split[1]);
        for (unsigned int i = 0; i < 4; ++i) {
            positions[2 * i] = fit->box[0] + (strip[i].x - fit->split[0]) * sx;
            positions[2 * i + 1] = fit->box[1] + (strip[i].y - fit->split[1]) * sy;
        }
        gles_vertex_pointer(2, GL_FLOAT, 0, positions);
    } else
        gles_vertex_pointer(2, GL_SHORT, sizeof strip[0], &strip[0].x);
    gles_tex_coord_pointer(2, GL_SHORT, sizeof strip[0], &strip[0].u);
    gles_draw_arrays(GL_TRIANGLE_STRIP, 0, 4);
    return 0;
}

static X70_SHARED struct texture textures[FOCAL_LAYER_GL_IMAGES];
static X70_SHARED struct {
    volatile unsigned int sequence;
    struct Focal_LayerGLImage image;
} images[FOCAL_LAYER_GL_IMAGES];
static X70_SHARED int drawer;

static unsigned int power_of_two(unsigned int value)
{
    unsigned int size = 8;
    while (size < value) size *= 2u;
    return size;
}

/* Room for the converted copy: the whole image, or as many rows as a short
 * heap gives. Without this a refused block left the image blank for as long as
 * the heap stayed short (the X-T20's group strip, 158,400 bytes). */
static uint32_t *stage(const struct Focal_LayerGLImage *image, unsigned int *rows)
{
    for (*rows = image->height; *rows; *rows /= 2u) {
        uint32_t *staging = Focal_LayerGL_customAllocate(image->width * *rows * 4u);
        if (staging) return staging;
    }
    return 0;
}

/* A,B,G,R words (alpha in the low byte) to R,G,B,A bytes, the whole image in
 * one call when the heap has room for it. The converted copy lasts for the
 * upload: the texture keeps the pixels, so of all the images at most one has
 * a copy at a time. */
static int upload(struct texture *texture, const struct Focal_LayerGLImage *image)
{
    const int direct = image->gl_order && image->pitch == image->width;
    uint32_t *staging = 0;
    unsigned int x, y, staging_rows = 0;

    if (!texture->name) {
        gles_gen_textures(1, &texture->name);
        if (!texture->name) return 0;
    }
    if (!direct && !(staging = stage(image, &staging_rows))) return 0;
    if (image->lease && !image->lease->acquire(image)) {
        if (staging) Focal_LayerGL_customRelease(staging);
        return 0;
    }
    gles_bind_texture(GL_TEXTURE_2D, texture->name);
    if (texture->width != image->width || texture->height != image->height) {
        texture->size_x = power_of_two(image->width);
        texture->size_y = power_of_two(image->height);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gles_tex_image2d(GL_TEXTURE_2D, 0, GL_RGBA, (int)texture->size_x, (int)texture->size_y,
                         0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        texture->width = image->width;
        texture->height = image->height;
    }
    if (direct)
        gles_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, 0, (int)image->width, (int)image->height,
                             GL_RGBA, GL_UNSIGNED_BYTE, image->pixels);
    for (unsigned int top = 0; !direct && top < image->height; top += staging_rows) {
        const unsigned int left = image->height - top;
        const unsigned int rows = left < staging_rows ? left : staging_rows;
        for (y = 0; y < rows; ++y) {
            const uint32_t *source = image->pixels + (top + y) * image->pitch;
            uint32_t *row = staging + y * image->width;
            for (x = 0; x < image->width; ++x) row[x] = __builtin_bswap32(source[x]);
        }
        gles_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, (int)top, (int)image->width, (int)rows,
                             GL_RGBA, GL_UNSIGNED_BYTE, staging);
    }
    if (staging) Focal_LayerGL_customRelease(staging);
    texture->revision = image->revision;
    texture->pixels = image->pixels;
    texture->fit_pixels = image->fit_pixels;
    if (image->lease) image->lease->release();
    return 1;
}

static int pixel_edge(int edge, int layout, int output)
{
    return (edge * output + layout / 2) / layout;
}

static int fit_box(const struct Focal_LayerGLCustomFrame *frame,
                        const struct Focal_LayerGLImage *image, struct image_fit *fit)
{
    const struct Focal_LayerGL *batch = frame->batch;
    const int band = batch->view_scale_width != 0;
    const int width = band ? batch->viewport_width : frame->width;
    const int height = band ? batch->view_output_height : frame->height;
    const int left = pixel_edge(frame->box[0], frame->width, width);
    const int right = pixel_edge(frame->box[2], frame->width, width);
    const int top = pixel_edge(frame->box[1], frame->height, height);
    const int bottom = pixel_edge(frame->box[3], frame->height, height);
    const int scale_x = (right - left) / (int)image->width;
    const int scale_y = (bottom - top) / (int)image->height;
    const int scale = scale_x < scale_y ? scale_x : scale_y;
    if (scale < 1) return 0;
    const int w = scale * (int)image->width;
    const int h = scale * (int)image->height;
    const int x = left + (right - left - w) / 2;
    const int y = top + (bottom - top - h) / 2;
    /* Choose the rectangle in whole scanout pixels first. Project that same
     * rectangle back into each band's coordinates, including partial replays. */
    const float step_x = (float)frame->width / width;
    const float step_y = band ? (float)(batch->view_band_bottom - batch->view_band_top) /
        batch->view_band_height : 1.0f;
    const int logical_top = band ? batch->view_band_top : 0;
    const int physical_top = band ? batch->view_band_pixel_top : 0;
    fit->box[0] = x * step_x;
    fit->box[1] = logical_top + (y - physical_top) * step_y;
    fit->box[2] = (x + w) * step_x;
    fit->box[3] = logical_top + (y + h - physical_top) * step_y;
    for (unsigned int edge = 0; edge < 4; ++edge) {
        const float value = fit->box[edge];
        int rounded = (int)value;
        if (edge < 2 && rounded > value) --rounded;
        if (edge >= 2 && rounded < value) ++rounded;
        fit->split[edge] = (short)(rounded < INT16_MIN ? INT16_MIN :
                                   rounded > INT16_MAX ? INT16_MAX : rounded);
    }
    return 1;
}

static int draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    struct texture *texture;
    (void)context;
    const struct Focal_LayerGLCustomValues values = Focal_LayerGL_readValues(frame);
    const unsigned int slot = FOCAL_LAYER_GL_IMAGE_SLOT(values.value);
    float tint[4];
    Focal_LayerGL_imageTint(values.value, tint);
    /* Layout can replace a slot while the render task reads it. Borrow the
     * whole descriptor from one publication, then pin its source on upload. */
    const unsigned int sequence = images[slot].sequence;
    __sync_synchronize();
    struct Focal_LayerGLImage snapshot = images[slot].image;
    __sync_synchronize();
    const struct Focal_LayerGLImage *image = &snapshot;
    texture = &textures[slot];
    const int torn = (sequence & 1u) || images[slot].sequence != sequence;
    if (torn || (image->revision != values.param && texture->name && texture->revision == values.param)) {
        /* The next layout has already published another picture. This frame's
         * own is still in the texture unless it was never drawn: show that,
         * or what the texture holds rather than nothing for a frame. */
        if (!texture->name || !texture->width) return 0;
        snapshot = (struct Focal_LayerGLImage){
            .pixels = texture->pixels, .width = texture->width, .height = texture->height,
            .revision = texture->revision, .fit_pixels = texture->fit_pixels,
        };
    } else {
        if (!image->pixels) return 0;
        if ((!texture->name || texture->revision != image->revision || texture->pixels != image->pixels ||
             texture->width != image->width || texture->height != image->height) &&
            !upload(texture, image)) return 0;
    }
    if (!texture->name) return 0;
    struct image_fit fit;
    const short *box = frame->box;
    if (image->fit_pixels) {
        if (!fit_box(frame, image, &fit)) return 0;
        box = fit.split;
    }
    if (box[2] <= box[0] || box[3] <= box[1]) return 0;
    struct Focal_LayerGLVertex vertices[4];
    const uint32_t light = (uint32_t)(frame->light * 255 + 0.5f);
    const uint32_t paint = light | light << 8 | light << 16 | ((uint32_t)(frame->opacity * 255 + 0.5f) << 24);
    store_quad(vertices, box[0], box[1], box[2], box[3], 0, 0,
               image->width, image->height, paint, paint, 0);
    /* The batch's state may be a solid fill's: set every input this draw uses. */
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
    if (frame->split_filter) gles_enable_client_state(GL_COLOR_ARRAY);
    else gles_disable_client_state(GL_COLOR_ARRAY);
    gles_enable(GL_TEXTURE_2D);
    gles_enable(GL_BLEND);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    gles_color4_float(tint[0] * frame->light, tint[1] * frame->light, tint[2] * frame->light,
                      tint[3] * frame->opacity);
    gles_bind_texture(GL_TEXTURE_2D, texture->name);
    {
        const int filter = values.value & FOCAL_LAYER_GL_IMAGE_SMOOTH ? GL_LINEAR : GL_NEAREST;
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    }
    gles_matrix_mode(GL_TEXTURE);
    gles_load_identity();
    gles_scale_float(1.0f / (float)texture->size_x, 1.0f / (float)texture->size_y, 1);
    gles_matrix_mode(GL_MODELVIEW);
    return Focal_LayerGL_splitQuad(frame, vertices, draw_quad,
                                   image->fit_pixels ? &fit : 0);
}

static void destroy(void *context, const void *owner)
{
    (void)context;
    (void)owner;
    for (unsigned int i = 0; i < FOCAL_LAYER_GL_IMAGES; ++i) {
        if (textures[i].name) gles_delete_textures(1, &textures[i].name);
        textures[i] = (struct texture){0};
    }
}

int Focal_LayerGL_imageDrawer(void)
{
    static const struct Focal_LayerGLCustom custom = {.draw = draw, .destroy = destroy, .dims = 1};
    if (!drawer) {
        drawer = Focal_LayerGL_registerEnabledCustom(&custom);
    }
    return drawer > 0 ? drawer : 0;
}

int Focal_LayerGL_imageDrawerId(void)
{
    return drawer > 0 ? drawer : 0;
}

int Focal_LayerGL_setImage(unsigned int slot, const struct Focal_LayerGLImage *image)
{
    if (slot >= FOCAL_LAYER_GL_IMAGES || !image->pixels || !image->width || !image->height ||
        image->width > ROW) return -1;
    __sync_add_and_fetch(&images[slot].sequence, 1);
    images[slot].image = *image;
    __sync_add_and_fetch(&images[slot].sequence, 1);
    return 0;
}
