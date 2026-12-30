#include "include/focal_software_renderer.h"
#include "../gl-renderer/custom.h"
#include "../gl-renderer/include/focal_software_rows.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

static struct Focal_SoftwareDrawer drawers[FOCAL_LAYER_GL_CUSTOMS];

int Focal_Software_setDrawer(int id, const struct Focal_SoftwareDrawer *drawer)
{
    if (id < 1 || (unsigned int)id > Focal_LayerGL_customCount || !drawer || !drawer->draw) return -1;
    drawers[id - 1] = *drawer;
    return 0;
}

static float clamp_texel(float value, unsigned int size)
{
    if (value < 0.0f) return 0.0f;
    if (value > size - 1u) return (float)(size - 1u);
    return value;
}

static unsigned int read_channel(const struct Focal_BatchTexture *page,
                                 unsigned int texel, unsigned int channel)
{
    switch (page->format) {
    case FOCAL_TEXTURE_ALPHA8:
        return channel == 3 ? page->pixels[texel] : 255;
    case FOCAL_TEXTURE_RGBA8:
        return page->pixels[texel * 4u + channel];
    case FOCAL_TEXTURE_RGBA4: {
        unsigned short rgba;
        memcpy(&rgba, page->pixels + texel * sizeof rgba, sizeof rgba);
        return ((rgba >> (12u - channel * 4u)) & 15u) * 17u;
    }
    }
    return 0;
}

/* GL_LINEAR with CLAMP_TO_EDGE, at texel centers n + 0.5. */
static unsigned int sample(const struct Focal_BatchTexture *page,
                           float u, float v, unsigned int channel)
{
    float x = clamp_texel(u - (page->linear ? 0.5f : 0.0f), page->size);
    float y = clamp_texel(v - (page->linear ? 0.5f : 0.0f), page->size);
    unsigned int x0 = (unsigned int)x, y0 = (unsigned int)y;
    unsigned int first = y0 * page->size + x0;
    if (!page->linear) return read_channel(page, first, channel);
    unsigned int next_x = x0 + 1u < page->size;
    unsigned int next_y = y0 + 1u < page->size ? page->size : 0;
    float dx = x - x0, dy = y - y0;
    float top = read_channel(page, first, channel) * (1.0f - dx)
        + read_channel(page, first + next_x, channel) * dx;
    float bottom = read_channel(page, first + next_y, channel) * (1.0f - dx)
        + read_channel(page, first + next_y + next_x, channel) * dx;
    return (unsigned int)(top * (1.0f - dy) + bottom * dy + 0.5f);
}

static void fill_row(unsigned char *dest, int pixels, const unsigned char rgba[4])
{
    unsigned int color;
    memcpy(&color, rgba, sizeof color);
    for (int x = 0; x < pixels; ++x, dest += 4)
        memcpy(dest, &color, sizeof color);
}

static void fill_rect(unsigned char *pixels, int width, int height, size_t stride,
                      const unsigned char rgba[4])
{
    const size_t bytes = (size_t)width * 4u;
    fill_row(pixels, width, rgba);
    for (int y = 1; y < height; ++y)
        memcpy(pixels + (size_t)y * stride, pixels, bytes);
}

static int solid_quad(const struct Focal_LayerGLVertex *v)
{
    if (v[0].rgba[3] != 255) return 0;
    for (unsigned int i = 0; i < 4; ++i)
        if (v[i].u != 1 || v[i].v != 1 || memcmp(v[0].rgba, v[i].rgba, 4))
            return 0;
    return 1;
}

static int unscaled_glyph(const struct Focal_LayerGLVertex *v,
                          const struct Focal_BatchTexture *page)
{
    if (page->linear || page->format != FOCAL_TEXTURE_ALPHA8 ||
        v[2].x <= v[0].x || v[2].y <= v[0].y ||
        v[1].u - v[0].u != v[2].x - v[0].x ||
        v[3].v - v[0].v != v[2].y - v[0].y ||
        v[0].u < 0 || v[0].v < 0 ||
        (unsigned int)v[1].u > page->size || (unsigned int)v[3].v > page->size)
        return 0;
    for (unsigned int i = 1; i < 4; ++i)
        if (memcmp(v[0].rgba, v[i].rgba, 4)) return 0;
    return 1;
}

static void draw_glyph_row(unsigned char *dst, const unsigned char *coverage,
                           int pixels, const unsigned char paint[4])
{
    for (int x = 0; x < pixels; ++x, dst += 4) {
        unsigned int alpha = Focal_Software_roundedByte(coverage[x] * paint[3]);
        if (!alpha) continue;
        unsigned int inverse = 255u - alpha;
        for (unsigned int channel = 0; channel < 3; ++channel)
            dst[channel] = (unsigned char)Focal_Software_roundedByte(paint[channel] * alpha + dst[channel] * inverse);
        dst[3] = (unsigned char)(alpha + Focal_Software_roundedByte(dst[3] * inverse));
    }
}

void Focal_Software_drawQuad(const struct Focal_LayerGLVertex *v, const short clip[4],
                      const struct Focal_BatchTexture *page, int shape_atlas,
                      unsigned char *pixels, int width, int height)
{
    int x0 = v[0].x, x1 = v[2].x, y0 = v[0].y, y1 = v[2].y;
    int left = Focal_Software_max(0, Focal_Software_max(clip[0], Focal_Software_min(x0, x1)));
    int top = Focal_Software_max(0, Focal_Software_max(clip[1], Focal_Software_min(y0, y1)));
    int right = Focal_Software_min(width, Focal_Software_min(clip[2], Focal_Software_max(x0, x1)));
    int bottom = Focal_Software_min(height, Focal_Software_min(clip[3], Focal_Software_max(y0, y1)));
    if (right <= left || bottom <= top) return;
    if (shape_atlas && solid_quad(v)) {
        fill_rect(pixels + ((size_t)top * width + left) * 4u, right - left, bottom - top,
                  (size_t)width * 4u, v[0].rgba);
        return;
    }
    if (unscaled_glyph(v, page)) {
        for (int y = top; y < bottom; ++y) {
            const unsigned char *source = page->pixels +
                (v[0].v + y - y0) * page->size + v[0].u + left - x0;
            unsigned char *dest = pixels + ((size_t)y * width + left) * 4u;
            draw_glyph_row(dest, source, right - left, v[0].rgba);
        }
        return;
    }

    float du = (float)(v[1].u - v[0].u) / (x1 - x0);
    float dv = (float)(v[3].v - v[0].v) / (y1 - y0);
    for (int y = top; y < bottom; ++y) {
        float tex_y = v[0].v + (y + 0.5f - y0) * dv;
        const float fy = (y + 0.5f - y0) / (float)(y1 - y0);
        unsigned char *dst = pixels + ((size_t)y * width + left) * 4u;
        for (int x = left; x < right; ++x, dst += 4) {
            float tex_x = v[0].u + (x + 0.5f - x0) * du;
            const float fx = (x + 0.5f - x0) / (float)(x1 - x0);
            unsigned int paint[4];
            for (unsigned int channel = 0; channel < 4; ++channel) {
                const float upper = v[0].rgba[channel] +
                    (v[1].rgba[channel] - v[0].rgba[channel]) * fx;
                const float lower = v[3].rgba[channel] +
                    (v[2].rgba[channel] - v[3].rgba[channel]) * fx;
                paint[channel] = (unsigned int)(upper + (lower - upper) * fy + 0.5f);
            }
            unsigned int alpha = Focal_Software_roundedByte(sample(page, tex_x, tex_y, 3) * paint[3]);
            unsigned int inverse = 255u - alpha;
            for (unsigned int channel = 0; channel < 3; ++channel) {
                unsigned int color = paint[channel];
                if (page->format != FOCAL_TEXTURE_ALPHA8)
                    color = Focal_Software_roundedByte(color * sample(page, tex_x, tex_y, channel));
                dst[channel] = (unsigned char)Focal_Software_roundedByte(color * alpha + dst[channel] * inverse);
            }
            dst[3] = (unsigned char)(alpha + Focal_Software_roundedByte(dst[3] * inverse));
        }
    }
}

/* Draw one quad into rows [first_row, first_row + rows) of the frame: the
 * quad and its clip move up by first_row, so every pixel gets the texel and
 * the paint it has in a whole-frame drawing. Return -1 for a quad that
 * reaches the rows and has no place in a vertex after moving. */
static int draw_quad_rows(const struct Focal_LayerGLVertex *v, const short clip[4],
                          const struct Focal_BatchTexture *page, int shape_atlas,
                          unsigned char *pixels, int width, int first_row, int rows)
{
    const int last_row = first_row + rows;
    struct Focal_LayerGLVertex moved[4];
    short moved_clip[4];
    if (!first_row) {
        Focal_Software_drawQuad(v, clip, page, shape_atlas, pixels, width, rows);
        return 0;
    }
    if (Focal_Software_max(v[0].y, v[2].y) <= first_row ||
        Focal_Software_min(v[0].y, v[2].y) >= last_row ||
        clip[3] <= first_row || clip[1] >= last_row) return 0;
    memcpy(moved, v, sizeof moved);
    for (unsigned int i = 0; i < 4; ++i) {
        const int y = v[i].y - first_row;
        if (y < SHRT_MIN) return -1;
        moved[i].y = (short)y;
    }
    moved_clip[0] = clip[0];
    moved_clip[1] = (short)(Focal_Software_max(clip[1], first_row) - first_row);
    moved_clip[2] = clip[2];
    moved_clip[3] = (short)(Focal_Software_min(clip[3], last_row) - first_row);
    Focal_Software_drawQuad(moved, moved_clip, page, shape_atlas, pixels, width, rows);
    return 0;
}

int Focal_Software_drawRows(const struct Focal_LayerGL *batch,
                            const struct x70_glyphs *glyphs,
                            const struct x70_vector_atlases *vectors,
                            Focal_VectorPixels vector_pixels,
                            unsigned char *pixels, int width, int first_row, int rows,
                            const unsigned char clear[4])
{
    if (!batch || !pixels || width <= 0 || rows <= 0 || first_row < 0 ||
        first_row > SHRT_MAX - rows ||
        (size_t)width > SIZE_MAX / 4u / (size_t)rows) return -1;
    size_t length = (size_t)width * rows * 4u;
    if (clear) {
        unsigned char premultiplied[4] = {
            Focal_Software_roundedByte(clear[0] * clear[3]), Focal_Software_roundedByte(clear[1] * clear[3]),
            Focal_Software_roundedByte(clear[2] * clear[3]), clear[3],
        };
        fill_rect(pixels, width, rows, (size_t)width * 4u, premultiplied);
    } else {
        memset(pixels, 0, length);
    }

    const struct Focal_LayerGLCustomFrame *release_frames[FOCAL_LAYER_GL_CUSTOMS];
    void *states[FOCAL_LAYER_GL_CUSTOMS] = {0};
    unsigned char *target = pixels;
    struct Focal_SoftwareDrawContext context = {
        .glyphs = glyphs, .vectors = vectors, .vector_pixels = vector_pixels,
        .length = length, .target = &target,
    };
    int rc = 0;

    for (unsigned int i = 0; i < batch->span_count; ++i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[i];
        if (span->texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) {
            const unsigned int id = batch->custom[span->first].id;
            if (!id || id > Focal_LayerGL_customCount || !Focal_LayerGL_customEnabled(id - 1u))
                continue;
            const struct Focal_SoftwareDrawer *drawer = &drawers[id - 1u];
            if (drawer->draw) {
                /* A drawer draws a whole frame; it has no rows to draw into. */
                if (first_row) { rc = -4; break; }
                release_frames[id - 1u] = &batch->custom[span->first].frame;
                struct Focal_LayerGLCustomFrame frame = *release_frames[id - 1u];
                frame.width = width;
                frame.height = rows;
                context.state = &states[id - 1u];
                rc = drawer->draw(&frame, &context);
                if (rc) break;
            }
            continue;
        }
        struct Focal_BatchTexture page = Focal_Batch_texture(batch, glyphs, vectors,
                                                            vector_pixels, span->texture);
        if (!page.pixels) { rc = -2; break; }
        for (unsigned int quad = span->first; quad < (unsigned int)span->first + span->count; ++quad)
            if (draw_quad_rows(&batch->vertices[quad * 4u], span->clip, &page,
                               span->texture == 0, target, width, first_row, rows)) {
                rc = -3;
                break;
            }
        if (rc) break;
    }

    for (unsigned int i = 0; i < Focal_LayerGL_customCount; ++i) {
        const struct Focal_SoftwareDrawer *drawer = &drawers[i];
        if (!states[i] || !drawer->release) continue;
        struct Focal_LayerGLCustomFrame frame = *release_frames[i];
        frame.width = width;
        frame.height = rows;
        drawer->release(&frame, states[i]);
    }
    if (rc) return rc;

    /* Drawing over an opaque clear stays opaque. Otherwise, convert to straight alpha. */
    if (clear && clear[3] == 255) return 0;

    for (size_t i = 0; i < length; i += 4) {
        unsigned int alpha = pixels[i + 3];
        if (!alpha || alpha == 255) continue;
        for (unsigned int channel = 0; channel < 3; ++channel) {
            unsigned int value = (pixels[i + channel] * 255u + alpha / 2u) / alpha;
            pixels[i + channel] = (unsigned char)Focal_Software_min((int)value, 255);
        }
    }
    return 0;
}

int Focal_Software_draw(const struct Focal_LayerGL *batch,
                        const struct x70_glyphs *glyphs,
                        const struct x70_vector_atlases *vectors,
                        Focal_VectorPixels vector_pixels,
                        unsigned char *pixels, int width, int height,
                        const unsigned char clear[4])
{
    return Focal_Software_drawRows(batch, glyphs, vectors, vector_pixels, pixels, width, 0,
                                   height, clear);
}
