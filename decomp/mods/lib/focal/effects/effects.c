#include "focal_effects_payloads.h"
#include "focal_corner_mask.h"
#include "focal_layer_gl.h"
#include "focal_effects_refraction.h"
#include "focal_effects_fades.h"
#include "fm_gl_display.h"
#include "api.h"
#include "x70_gles.h"
#include <string.h>
#include "focal_live_backdrop.h"

/* Some targets expose only scalar texture environment parameters. */
#pragma weak gles_tex_env_vector

#ifndef GL_ZERO
#define GL_ZERO 0u
#endif
#ifndef GL_FUNC_ADD
#define GL_FUNC_ADD 0x8006u
#endif
#ifndef GL_FUNC_REVERSE_SUBTRACT
#define GL_FUNC_REVERSE_SUBTRACT 0x800bu
#endif
#ifndef GL_RGB_SCALE
#define GL_RGB_SCALE 0x8573u
#endif
#ifndef GL_INTERPOLATE
#define GL_INTERPOLATE 0x8575u
#endif
#ifndef GL_SUBTRACT
#define GL_SUBTRACT 0x84e7u
#endif
#ifndef GL_DOT3_RGB
#define GL_DOT3_RGB 0x86aeu
#endif
#ifndef GL_PRIMARY_COLOR
#define GL_PRIMARY_COLOR 0x8577u
#endif
#ifndef GL_SOURCE1_ALPHA
#define GL_SOURCE1_ALPHA 0x8589u
#endif
#ifndef GL_SOURCE2_RGB
#define GL_SOURCE2_RGB 0x8582u
#endif
#ifndef GL_OPERAND1_ALPHA
#define GL_OPERAND1_ALPHA 0x8599u
#endif
#ifndef GL_OPERAND2_RGB
#define GL_OPERAND2_RGB 0x8592u
#endif

#if FOCAL_FLUID_LIVE_BACKDROP
#define SCRATCH_COUNT 9
#else
#define SCRATCH_COUNT 8
#endif
#define MASK_CACHE_COUNT 12
#define MAX_EFFECT_VERTS 128
#define MAX_EFFECT_INDICES 384
#define MAX_GL_FBO_SIZE 2048

struct effect_vertex {
    float x, y;
    float u0, v0;
    float u1, v1;
};

struct scratch_target {
    unsigned int fbo, tex;
    int w, h;
};

/* Mapping from layout space to a copied color texture (GL's Y points up). */
struct capture {
    struct scratch_target storage;
    int x, y, w, h;
    float origin_x, origin_y, scale_x, scale_y;
};

struct corner_strip {
    struct capture capture;
    struct FM_Rect clip;
};

struct corner_frame {
    struct corner_strip strips[2];
    struct Focal_LayerGLCornerClip corner;
};

struct blur_frame {
    struct scratch_target surface;
    int fx0, fy0, cw, ch;
    short clip[4];
    float sigma_x, sigma_y, opacity;
    int active;
};

struct mask_entry {
    unsigned int tex;
    int w, h;
    float rx, ry, power;
    int concave;
    unsigned int stamp;
};



struct effect_slot {
    struct effect_slot *next;
    void *(*allocate)(unsigned int bytes);
    void (*release)(void *block);
    unsigned char *mask_pixels;
    unsigned int drawers;
    const void *owner;
    unsigned int quad_vbo, quad_ibo;
    unsigned int mesh_buffers[2];
    struct Focal_EffectsMeshStorage *mesh;
    struct scratch_target scratch[SCRATCH_COUNT];
    struct scratch_target opaque_capture;
    struct blur_frame blur_stack[FOCAL_LAYER_GL_LAYER_DEPTH];
    int blur_depth;
    struct corner_frame corner_stack[FOCAL_LAYER_GL_LAYER_DEPTH];
    int corner_depth;
    struct mask_entry masks[MASK_CACHE_COUNT];
    unsigned int mask_stamp;
#if FOCAL_FLUID_LIVE_BACKDROP
    unsigned short *live_pixels;
    unsigned int live_tex;
    int live_tw, live_th;
    int live_key[8];
    unsigned int live_revision;
#endif
};

static struct effect_slot *effect_slots;
static int (*blur_four_taps)(int x, int y, int w, int h, int tw, int th,
                          int dst_x, int dst_y, int dst_w, int dst_h, float dx, float dy);

void Focal_Effects_setBlurFourTaps(int (*draw)(int, int, int, int, int, int,
                                              int, int, int, int, float, float))
{
    blur_four_taps = draw;
}


static int min_i(int a, int b) { return a < b ? a : b; }
static int max_i(int a, int b) { return a > b ? a : b; }
static float min_f(float a, float b) { return a < b ? a : b; }
static float max_f(float a, float b) { return a > b ? a : b; }
static float clamp_f(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float m_fabsf(float x) { return __builtin_fabsf(x); }


static int m_floor_i(float x)
{
    int i = (int)x;
    return (float)i > x ? i - 1 : i;
}

static int m_ceil_i(float x)
{
    int i = (int)x;
    return (float)i < x ? i + 1 : i;
}

static int next_pot(int value, int max_size)
{
    int p = 8;
    while (p < value && p < max_size) p <<= 1;
    return p > max_size ? max_size : p;
}

static struct effect_slot *find_slot(const void *owner)
{
    for (struct effect_slot *slot = effect_slots; slot; slot = slot->next)
        if (slot->owner == owner) return slot;
    return 0;
}

static struct effect_slot *get_slot(const struct Focal_LayerGL *batch, unsigned int drawer)
{
    struct effect_slot *slot = find_slot(batch);
    if (slot) {
        slot->drawers |= 1u << drawer;
        return slot;
    }
    if (!batch->allocate || !batch->release) return 0;
    slot = batch->allocate(sizeof *slot);
    if (!slot) return 0;
    memset(slot, 0, sizeof *slot);
    slot->owner = batch;
    slot->allocate = batch->allocate;
    slot->release = batch->release;
    slot->drawers = 1u << drawer;
    slot->next = effect_slots;
    effect_slots = slot;
    return slot;
}

static int ensure_mask_pixels(struct effect_slot *slot)
{
    if (!slot->mask_pixels)
        slot->mask_pixels = slot->allocate(FOCAL_CORNER_MASK_SIZE * FOCAL_CORNER_MASK_SIZE);
    return slot->mask_pixels ? 0 : -1;
}

static int ensure_quad_buffers(struct effect_slot *slot)
{
    if (!slot->quad_vbo) {
        unsigned int bufs[2] = {0, 0};
        gles_gen_buffers(2, bufs);
        if (!bufs[0] || !bufs[1]) {
            if (bufs[0] || bufs[1]) gles_delete_buffers(2, bufs);
            return -1;
        }
        slot->quad_vbo = bufs[0];
        slot->quad_ibo = bufs[1];
        gles_bind_buffer(GL_ARRAY_BUFFER, slot->quad_vbo);
        gles_buffer_data(GL_ARRAY_BUFFER,
            (int)(MAX_EFFECT_VERTS * (sizeof(struct effect_vertex) + sizeof(uint32_t))), 0, GL_DYNAMIC_DRAW);
        gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, slot->quad_ibo);
        gles_buffer_data(GL_ELEMENT_ARRAY_BUFFER,
            (int)(MAX_EFFECT_INDICES * sizeof(unsigned short)), 0, GL_DYNAMIC_DRAW);
    }
    return 0;
}

static void create_texture(unsigned int *texture, int filter)
{
    gles_gen_textures(1, texture);
    if (!*texture) return;
    gles_bind_texture(GL_TEXTURE_2D, *texture);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static int texture_storage(unsigned int *tex, int *tw, int *th, int w, int h,
                           int filter, unsigned int format)
{
    if (w > MAX_GL_FBO_SIZE || h > MAX_GL_FBO_SIZE) return -1;
    gles_active_texture(GL_TEXTURE0);
    if (!*tex) create_texture(tex, filter);
    else gles_bind_texture(GL_TEXTURE_2D, *tex);
    if (!*tex) return -1;
    if (w > *tw || h > *th) {
        *tw = max_i(*tw, next_pot(w, MAX_GL_FBO_SIZE));
        *th = max_i(*th, next_pot(h, MAX_GL_FBO_SIZE));
        gles_tex_image2d(GL_TEXTURE_2D, 0, format, *tw, *th, 0, format, GL_UNSIGNED_BYTE, 0);
    }
    return 0;
}

static int target_storage(struct scratch_target *target, int w, int h, int filter)
{
    if (target->fbo && target->w >= w && target->h >= h) return 0;
    if (texture_storage(&target->tex, &target->w, &target->h, w, h, filter, GL_RGBA)) return -1;
    if (!target->fbo) gles_gen_framebuffers(1, &target->fbo);
    if (!target->fbo) return -1;
    gles_bind_framebuffer(GL_FRAMEBUFFER, target->fbo);
    gles_framebuffer_texture2d(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->tex, 0);
    if (gles_check_framebuffer_status(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) return 0;
    gles_delete_framebuffers(1, &target->fbo);
    target->fbo = 0;
    return -1;
}

static int ensure_scratch(struct effect_slot *slot, int index, int w, int h)
{
    return target_storage(&slot->scratch[index], w, h, index == 4 ? GL_NEAREST : GL_LINEAR);
}

static void bind_quad_attribs(const struct effect_slot *slot, int use_unit1)
{
    gles_bind_buffer(GL_ARRAY_BUFFER, slot->quad_vbo);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, slot->quad_ibo);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_disable_client_state(GL_COLOR_ARRAY);
    gles_vertex_pointer(2, GL_FLOAT, sizeof(struct effect_vertex),
        (const void *)__builtin_offsetof(struct effect_vertex, x));
    gles_client_active_texture(GL_TEXTURE0);
    gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_tex_coord_pointer(2, GL_FLOAT, sizeof(struct effect_vertex),
        (const void *)__builtin_offsetof(struct effect_vertex, u0));
    gles_client_active_texture(GL_TEXTURE1);
    if (use_unit1) {
        gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
        gles_tex_coord_pointer(2, GL_FLOAT, sizeof(struct effect_vertex),
            (const void *)__builtin_offsetof(struct effect_vertex, u1));
    } else {
        gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    }
    gles_client_active_texture(GL_TEXTURE0);
}

static void reset_texture_units(void)
{
    gles_active_texture(GL_TEXTURE1);
    gles_disable(GL_TEXTURE_2D);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    gles_matrix_mode(GL_TEXTURE);
    gles_load_identity();
    gles_client_active_texture(GL_TEXTURE1);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);

    gles_active_texture(GL_TEXTURE0);
    gles_enable(GL_TEXTURE_2D);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    gles_matrix_mode(GL_TEXTURE);
    gles_load_identity();
    gles_client_active_texture(GL_TEXTURE0);
    gles_blend_equation(GL_FUNC_ADD);
}

static void submit_effect_quads(struct effect_slot *slot,
                                const struct effect_vertex *verts, unsigned int nverts,
                                const unsigned short *indices, unsigned int nindices)
{
    (void)slot;
    gles_buffer_sub_data(GL_ARRAY_BUFFER, 0, (int)(nverts * sizeof *verts), verts);
    gles_buffer_sub_data(GL_ELEMENT_ARRAY_BUFFER, 0, (int)(nindices * sizeof *indices), indices);
    gles_draw_elements(GL_TRIANGLES, (int)nindices, GL_UNSIGNED_SHORT, 0);
}

static void append_quad(struct effect_vertex *verts, unsigned int *nv,
                        unsigned short *indices, unsigned int *ni,
                        float x0, float y0, float x1, float y1,
                        float u0, float v0, float u1, float v1,
                        float au0, float av0, float au1, float av1)
{
    unsigned short b = (unsigned short)*nv;
    verts[b + 0] = (struct effect_vertex){x0, y0, u0, v0, au0, av0};
    verts[b + 1] = (struct effect_vertex){x1, y0, u1, v0, au1, av0};
    verts[b + 2] = (struct effect_vertex){x1, y1, u1, v1, au1, av1};
    verts[b + 3] = (struct effect_vertex){x0, y1, u0, v1, au0, av1};
    indices[*ni + 0] = b;
    indices[*ni + 1] = (unsigned short)(b + 1);
    indices[*ni + 2] = (unsigned short)(b + 2);
    indices[*ni + 3] = b;
    indices[*ni + 4] = (unsigned short)(b + 2);
    indices[*ni + 5] = (unsigned short)(b + 3);
    *nv += 4;
    *ni += 6;
}

/* Emit a quad covering [dst_x0..dst_x0+dst_w] x [dst_y0..dst_y0+dst_h] (FBO bottom-left
 * pixel space) sampling [src_x0..src_x0+src_w] x [src_y0..src_y0+src_h] inside POT (tex_w x tex_h)
 * shifted by (dx, dy) src texels. Split at the shifted boundary so UVs never leave
 * [0.5/tex_w, (src_w - 0.5)/tex_w] when clamping, or [-0.5/tex_w, (src_w + 0.5)/tex_w] into
 * a 1-texel transparent border when `clamp_edges == 0`. */
static void submit_shifted_pass(struct effect_slot *slot,
                                int dst_x0, int dst_y0, int dst_w, int dst_h,
                                int src_x0, int src_y0,
                                int src_w, int src_h, int tex_w, int tex_h,
                                float dx, float dy, int clamp_edges)
{
    struct effect_vertex verts[36]; /* At most 3 x 3 pieces after clamping both axes. */
    unsigned short indices[54];
    unsigned int nv = 0, ni = 0;

    const float scale_x = (float)src_w / (float)dst_w;
    const float scale_y = (float)src_h / (float)dst_h;
    const float edge_pad = clamp_edges ? 0.5f : -0.5f;
    const float umin = ((float)src_x0 + edge_pad) / (float)tex_w;
    const float umax = ((float)(src_x0 + src_w) - edge_pad) / (float)tex_w;
    const float vmin = ((float)src_y0 + edge_pad) / (float)tex_h;
    const float vmax = ((float)(src_y0 + src_h) - edge_pad) / (float)tex_h;
    float xs[4], us[4], ys[4], vs[4];
    int nx = 0, ny = 0;

    const float cut_x0 = (edge_pad - dx) / scale_x;
    const float cut_x1 = ((float)src_w - edge_pad - dx) / scale_x;
    xs[nx++] = 0.0f;
    if (cut_x0 > 0.0f && cut_x0 < (float)dst_w) xs[nx++] = cut_x0;
    if (cut_x1 > xs[nx - 1] && cut_x1 < (float)dst_w) xs[nx++] = cut_x1;
    xs[nx++] = (float)dst_w;
    for (int i = 0; i < nx; ++i)
        us[i] = clamp_f(((float)src_x0 + xs[i] * scale_x + dx) / (float)tex_w, umin, umax);

    const float cut_y0 = (edge_pad - dy) / scale_y;
    const float cut_y1 = ((float)src_h - edge_pad - dy) / scale_y;
    ys[ny++] = 0.0f;
    if (cut_y0 > 0.0f && cut_y0 < (float)dst_h) ys[ny++] = cut_y0;
    if (cut_y1 > ys[ny - 1] && cut_y1 < (float)dst_h) ys[ny++] = cut_y1;
    ys[ny++] = (float)dst_h;
    for (int j = 0; j < ny; ++j)
        vs[j] = clamp_f(((float)src_y0 + ys[j] * scale_y + dy) / (float)tex_h, vmin, vmax);

    for (int j = 0; j + 1 < ny; ++j) {
        for (int i = 0; i + 1 < nx; ++i) {
            append_quad(verts, &nv, indices, &ni,
                (float)dst_x0 + xs[i], (float)dst_y0 + ys[j],
                (float)dst_x0 + xs[i + 1], (float)dst_y0 + ys[j + 1],
                us[i], vs[j], us[i + 1], vs[j + 1], 0, 0, 1, 1);
        }
    }
    submit_effect_quads(slot, verts, nv, indices, ni);
}

static void pixel_projection(const struct scratch_target *target);

/* 4-tap bilinear blur pass from `src_tex` (valid [src_x0..+src_w] x [src_y0..+src_h] in
 * src_tw x src_th) into `dst_fbo` (writing dst_x0..dst_x0+dst_w x dst_y0..dst_y0+dst_h).
 * Each tap samples at (+/- dx, +/- dy) source texels with weight ~0.25. */
static void blur_pass_into(struct effect_slot *slot,
                           unsigned int src_tex, int src_x0, int src_y0,
                           int src_w, int src_h, int src_tw, int src_th,
                           unsigned int dst_fbo, int dst_tw, int dst_th,
                           int dst_x0, int dst_y0, int dst_w, int dst_h,
                           float dx, float dy, int clamp_edges)
{
    static const float sx[4] = {-1.0f, 1.0f, -1.0f, 1.0f};
    static const float sy[4] = {-1.0f, -1.0f, 1.0f, 1.0f};
    const struct scratch_target target = {.fbo = dst_fbo, .w = dst_tw, .h = dst_th};
    pixel_projection(&target);
    if (!clamp_edges && (dst_x0 > 0 || dst_y0 > 0)) {
        const int cx0 = max_i(0, dst_x0 - 1);
        const int cy0 = max_i(0, dst_y0 - 1);
        const int cx1 = min_i(dst_tw, dst_x0 + dst_w + 1);
        const int cy1 = min_i(dst_th, dst_y0 + dst_h + 1);
        gles_enable(GL_SCISSOR_TEST);
        gles_scissor(cx0, cy0, max_i(0, cx1 - cx0), max_i(0, cy1 - cy0));
        gles_color_mask(1, 1, 1, 1);
        gles_clear_color_float(0.0f, 0.0f, 0.0f, 0.0f);
        gles_clear(GL_COLOR_BUFFER_BIT);
    }
    gles_disable(GL_SCISSOR_TEST);
    gles_bind_texture(GL_TEXTURE_2D, src_tex);
    if (clamp_edges && blur_four_taps &&
        blur_four_taps(src_x0, src_y0, src_w, src_h, src_tw, src_th,
                                  dst_x0, dst_y0, dst_w, dst_h, dx, dy)) return;
    bind_quad_attribs(slot, 0);
    gles_blend_func_separate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
    gles_disable(GL_BLEND);
    for (int t = 0; t < 4; ++t) {
        const float w = (t < 3 ? 64.5f : 63.5f) / 255.0f;
        gles_color4_float(w, w, w, w);
        if (t == 1) gles_enable(GL_BLEND);
        submit_shifted_pass(slot, dst_x0, dst_y0, dst_w, dst_h,
            src_x0, src_y0, src_w, src_h, src_tw, src_th,
            sx[t] * dx, sy[t] * dy, clamp_edges);
    }
}

struct sample_region {
    const struct scratch_target *image;
    int x, y, w, h;
};

/* Only neighboring pyramid levels depend on one another. Scratch 4 is
 * reserved for group coverage, and scratch 5 can also hold the UI capture. */
static int filter_region(struct effect_slot *slot, struct sample_region *src,
                         float sigma_x, float sigma_y, int clamp_edges)
{
    struct Focal_EffectsBlurPass passes[FOCAL_EFFECTS_BLUR_PASSES];
    const unsigned int count = Focal_Effects_blurPlan(src->w, src->h, sigma_x, sigma_y, passes);
    if (!count) return 0;
    const int border = !clamp_edges;
    const int last = 5;
    reset_texture_units();
    for (unsigned int i = 0; i < count; ++i) {
        const struct Focal_EffectsBlurPass *pass = &passes[i];
        const int index = i + 1 == count ? last : i % 2;
        if (ensure_scratch(slot, index, pass->width + border * 2, pass->height + border * 2))
            return -1;
        const struct scratch_target *dst = &slot->scratch[index];
        blur_pass_into(slot, src->image->tex, src->x, src->y, src->w, src->h, src->image->w,
                       src->image->h, dst->fbo, dst->w, dst->h, border, border,
                       pass->width, pass->height, pass->dx, pass->dy, clamp_edges);
        *src = (struct sample_region){dst, border, border, pass->width, pass->height};
    }
    return 1;
}

static int run_blur_pyramid(struct effect_slot *slot,
                            unsigned int src_tex, int w, int h, int tw, int th,
                            float sigma_x, float sigma_y, int clamp_edges,
                            int *out_w, int *out_h)
{
    const struct scratch_target input = {.tex = src_tex, .w = tw, .h = th};
    struct sample_region region = {&input, 0, 0, w, h};
    const int result = filter_region(slot, &region, sigma_x, sigma_y, clamp_edges);
    *out_w = w;
    *out_h = h;
    return result > 0 ? 5 : -1;
}

static void bind_texture(unsigned int unit, unsigned int texture, unsigned int mode)
{
    gles_active_texture(unit);
    gles_enable(GL_TEXTURE_2D);
    gles_bind_texture(GL_TEXTURE_2D, texture);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, mode);
}

static void combine_rgb(unsigned int mode, unsigned int a, unsigned int b, unsigned int operand)
{
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_COMBINE_RGB, mode);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE0_RGB, a);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE1_RGB, b);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_OPERAND1_RGB, operand);
}

static void combine_alpha(unsigned int mode, unsigned int source)
{
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, mode);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, source);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);
}

static void mask_stage(unsigned int mask, int inverse)
{
    bind_texture(GL_TEXTURE1, mask, GL_COMBINE);
    const unsigned int operand = inverse ? GL_ONE_MINUS_SRC_ALPHA : GL_SRC_ALPHA;
    combine_rgb(GL_MODULATE, GL_PREVIOUS, GL_TEXTURE, operand);
    combine_alpha(GL_MODULATE, GL_PREVIOUS);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE1_ALPHA, GL_TEXTURE);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_OPERAND1_ALPHA, operand);
}

static void pixel_projection(const struct scratch_target *target)
{
    gles_bind_framebuffer(GL_FRAMEBUFFER, target->fbo);
    gles_viewport(0, 0, target->w, target->h);
    gles_matrix_mode(GL_PROJECTION);
    gles_load_identity();
    gles_ortho_float(0, target->w, 0, target->h, -1, 1);
    gles_matrix_mode(GL_MODELVIEW);
}

static const unsigned short quad_indices[] = {0, 1, 2, 0, 2, 3};

static void texture_quad(struct effect_slot *slot, float w, float h,
                         float u0, float v0, float u1, float v1)
{
    const struct effect_vertex vertices[] = {
        {0, 0, 0, 0, 0, 0}, {w, 0, u0, 0, u1, 0},
        {w, h, u0, v0, u1, v1}, {0, h, 0, v0, 0, v1},
    };
    submit_effect_quads(slot, vertices, 4, quad_indices, 6);
}

/* Two fixed-function units first extract Rec.709 luma from the premultiplied
 * source. Desaturation interpolates; boosts add and subtract the two halves
 * of the signed chroma difference. Alpha always comes from the source. */
static struct scratch_target saturate(struct effect_slot *slot, struct scratch_target source,
                                      int w, int h, float saturation)
{
    if (!gles_tex_env_vector || saturation == 1) return source;
    if (ensure_scratch(slot, 6, w, h) || ensure_scratch(slot, 7, w, h)) return source;
    const struct scratch_target *luma = &slot->scratch[6], *output = &slot->scratch[7];
    const float u = (float)w / source.w, v = (float)h / source.h;
    const float lu = (float)w / luma->w, lv = (float)h / luma->h;
    static const float white[] = {1, 1, 1, 1};
    static const float rec709[] = {0.6063f, 0.8576f, 0.5361f, 1};

    pixel_projection(luma);
    gles_disable(GL_SCISSOR_TEST);
    gles_disable(GL_BLEND);
    bind_texture(GL_TEXTURE0, source.tex, GL_COMBINE);
    combine_rgb(GL_INTERPOLATE, GL_CONSTANT, GL_TEXTURE, GL_SRC_COLOR);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_PRIMARY_COLOR);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_ALPHA);
    combine_alpha(GL_REPLACE, GL_TEXTURE);
    gles_tex_env_vector(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, white);

    bind_texture(GL_TEXTURE1, source.tex, GL_COMBINE);
    combine_rgb(GL_DOT3_RGB, GL_PREVIOUS, GL_CONSTANT, GL_SRC_COLOR);
    combine_alpha(GL_REPLACE, GL_PREVIOUS);
    gles_tex_env_vector(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, rec709);
    gles_color4_float(1, 1, 1, 128.0f / 255.0f);
    bind_quad_attribs(slot, 1);
    texture_quad(slot, w, h, u, v, u, v);

    pixel_projection(output);
    /* GL_REPLACE preserves the primary alpha when the capture is RGB. */
    gles_color4_float(1, 1, 1, 1);
    bind_texture(GL_TEXTURE0, source.tex, GL_REPLACE);
    gles_active_texture(GL_TEXTURE1);
    gles_bind_texture(GL_TEXTURE_2D, luma->tex);
    if (saturation < 1) {
        const float factor[] = {0, 0, 0, saturation};
        combine_rgb(GL_INTERPOLATE, GL_PREVIOUS, GL_TEXTURE, GL_SRC_COLOR);
        gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_CONSTANT);
        gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_ALPHA);
        gles_tex_env_vector(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, factor);
        texture_quad(slot, w, h, u, v, lu, lv);
    } else {
        const float boost = min_f(4, saturation - 1);
        const int scale = boost > 2 ? 4 : boost > 1 ? 2 : 1;
        const float factor[] = {0, 0, 0, boost / scale};

        gles_disable(GL_TEXTURE_2D);
        texture_quad(slot, w, h, u, v, lu, lv);
        gles_enable(GL_TEXTURE_2D);
        combine_rgb(GL_SUBTRACT, GL_PREVIOUS, GL_TEXTURE, GL_SRC_COLOR);
        combine_alpha(GL_REPLACE, GL_CONSTANT);
        gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_RGB_SCALE, scale);
        gles_tex_env_vector(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, factor);
        gles_enable(GL_BLEND);
        gles_blend_func_separate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
        gles_draw_elements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);

        gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
        gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PREVIOUS);
        gles_blend_equation(GL_FUNC_REVERSE_SUBTRACT);
        gles_draw_elements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);
        gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_RGB_SCALE, 1);
    }
    reset_texture_units();
    return *output;
}

/* A clamped quadrant texture extends its last row and column along the
 * straight sides. Its key is independent of position and backdrop extent. */
static struct mask_entry *backdrop_mask(struct effect_slot *slot, float rx, float ry)
{
    int lru = 0;
    for (int i = 0; i < MASK_CACHE_COUNT; ++i) {
        struct mask_entry *e = &slot->masks[i];
        if (e->tex && e->power == 0 && e->rx == rx && e->ry == ry) {
            e->stamp = ++slot->mask_stamp;
            return e;
        }
        if (!e->tex) { lru = i; break; }
        if (e->stamp < slot->masks[lru].stamp) lru = i;
    }
    if (ensure_mask_pixels(slot)) return 0;
    struct mask_entry *e = &slot->masks[lru];
    int w = min_i(FOCAL_CORNER_MASK_SIZE, m_ceil_i((rx + 1) * 4) + 1);
    int h = min_i(FOCAL_CORNER_MASK_SIZE, m_ceil_i((ry + 1) * 4) + 1);
    if (texture_storage(&e->tex, &e->w, &e->h, w, h, GL_LINEAR, GL_ALPHA)) return 0;
    Focal_CornerMask_drawEllipse((unsigned int)e->w, (unsigned int)e->h, rx, ry, slot->mask_pixels,
                                 (unsigned int)e->w);
    gles_pixel_store(GL_UNPACK_ALIGNMENT, 1);
    gles_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, 0, e->w, e->h, GL_ALPHA, GL_UNSIGNED_BYTE, slot->mask_pixels);
    gles_pixel_store(GL_UNPACK_ALIGNMENT, 4);
    e->rx = rx;
    e->ry = ry;
    e->power = 0;
    e->stamp = ++slot->mask_stamp;
    return e;
}

static float backdrop_mask_uv(float distance, float radius, int size)
{
    return (0.5f + (distance + 0.5f) * (size - 1) / (radius + 1)) / size;
}

static unsigned int get_corner_mask(struct effect_slot *slot, float rx, float ry,
                                    float power, int concave,
                                    float *out_umin, float *out_vmin,
                                    float *out_umax, float *out_vmax)
{
    int lru = 0;
    for (int i = 0; i < MASK_CACHE_COUNT; ++i) {
        struct mask_entry *e = &slot->masks[i];
        if (e->tex && e->concave == concave &&
            m_fabsf(e->rx - rx) < 0.05f && m_fabsf(e->ry - ry) < 0.05f &&
            m_fabsf(e->power - power) < 0.01f) {
            e->stamp = ++slot->mask_stamp;
            const int exact = rx <= (float)e->w && ry <= (float)e->h &&
                e->w <= FOCAL_CORNER_MASK_SIZE && e->h <= FOCAL_CORNER_MASK_SIZE;
            *out_umin = exact ? 0.0f : 0.5f / (float)e->w;
            *out_vmin = exact ? 0.0f : 0.5f / (float)e->h;
            *out_umax = exact ? rx / (float)e->w : ((float)e->w - 0.5f) / (float)e->w;
            *out_vmax = exact ? ry / (float)e->h : ((float)e->h - 0.5f) / (float)e->h;
            return e->tex;
        }
        if (!e->tex) { lru = i; break; }
        if (e->stamp < slot->masks[lru].stamp) lru = i;
    }
    if (ensure_mask_pixels(slot)) return 0;
    struct mask_entry *entry = &slot->masks[lru];
    int mw = next_pot(max_i(8, min_i(FOCAL_CORNER_MASK_SIZE, m_ceil_i(rx))), FOCAL_CORNER_MASK_SIZE);
    int mh = next_pot(max_i(8, min_i(FOCAL_CORNER_MASK_SIZE, m_ceil_i(ry))), FOCAL_CORNER_MASK_SIZE);
    if (texture_storage(&entry->tex, &entry->w, &entry->h, mw, mh, GL_LINEAR, GL_ALPHA))
        return 0;
    mw = entry->w;
    mh = entry->h;
    if (mw > FOCAL_CORNER_MASK_SIZE) mw = FOCAL_CORNER_MASK_SIZE;
    if (mh > FOCAL_CORNER_MASK_SIZE) mh = FOCAL_CORNER_MASK_SIZE;
    const int exact = rx <= (float)mw && ry <= (float)mh;
    const float x_step = exact ? 1 : rx / (mw - 1), y_step = exact ? 1 : ry / (mh - 1);
    const float start = exact ? 0.5f : 0;
    const int width = exact ? min_i(mw, m_ceil_i(rx - 0.5f)) : mw;
    const int height = exact ? min_i(mh, m_ceil_i(ry - 0.5f)) : mh;
    const struct Focal_CornerSuperellipse mask = {
        .width = (unsigned int)width, .height = (unsigned int)height, .rx = rx, .ry = ry,
        .power = power, .start = start, .x_step = x_step, .y_step = y_step, .concave = concave};
    memset(slot->mask_pixels, 0, mw * mh);
    Focal_CornerMask_drawSuperellipse(&mask, slot->mask_pixels, (unsigned int)mw);
    gles_pixel_store(GL_UNPACK_ALIGNMENT, 1);
    gles_active_texture(GL_TEXTURE0);
    gles_bind_texture(GL_TEXTURE_2D, entry->tex);
    gles_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, 0, mw, mh, GL_ALPHA, GL_UNSIGNED_BYTE,
                         slot->mask_pixels);
    gles_pixel_store(GL_UNPACK_ALIGNMENT, 4);
    entry->rx = rx;
    entry->ry = ry;
    entry->power = power;
    entry->concave = concave;
    entry->stamp = ++slot->mask_stamp;
    *out_umin = exact ? 0.0f : 0.5f / (float)mw;
    *out_vmin = exact ? 0.0f : 0.5f / (float)mh;
    *out_umax = exact ? rx / (float)mw : ((float)mw - 0.5f) / (float)mw;
    *out_vmax = exact ? ry / (float)mh : ((float)mh - 0.5f) / (float)mh;
    return entry->tex;
}

struct target_map {
    int width, height, bottom, top;
    float ox, oy, sx, sy;
};

static struct target_map target_map(const struct Focal_LayerGL *batch,
                                    const struct Focal_GLTarget *target)
{
    const struct FM_Rect *box = &target->box;
    struct target_map map = {
        .width = box->right - box->left, .height = box->bottom - box->top,
        .ox = -box->left, .oy = box->bottom, .sx = 1, .sy = 1,
    };
    if (!target->framebuffer && batch) {
        if (batch->viewport_width) map.width = batch->viewport_width;
        if (batch->viewport_height) map.height = batch->viewport_height;
        if (batch->view_scale_width && batch->view_band_bottom > batch->view_band_top) {
            map.sx = (float)map.width / batch->view_scale_width;
            map.sy = (float)batch->view_band_height / (batch->view_band_bottom - batch->view_band_top);
            map.oy = batch->viewport_y + batch->view_band_bottom * map.sy;
            map.bottom = max_i(0, batch->viewport_y);
            map.top = min_i(map.height, batch->viewport_y + batch->view_band_height);
            if (batch->view_scissor_top) {
                map.bottom = max_i(map.bottom, batch->view_scissor_bottom);
                map.top = min_i(map.top, batch->view_scissor_top);
            }
            return map;
        }
    }
    map.top = map.height;
    return map;
}

static void set_target_viewport(const struct Focal_LayerGL *batch,
                                const struct Focal_GLTarget *target)
{
    const struct target_map map = target_map(batch, target);
    gles_viewport(0, 0, map.width, map.height);
    gles_matrix_mode(GL_PROJECTION);
    gles_load_identity();
    gles_ortho_float(-map.ox / map.sx, (map.width - map.ox) / map.sx,
                     map.oy / map.sy, (map.oy - map.height) / map.sy, -1, 1);
    gles_matrix_mode(GL_MODELVIEW);
    gles_load_identity();
}

static void restore_target(const struct Focal_LayerGL *batch,
                           const struct Focal_GLTarget *target)
{
    gles_bind_framebuffer(GL_FRAMEBUFFER, target->framebuffer);
    set_target_viewport(batch, target);
}

static int set_rt_scissor(const struct Focal_LayerGL *batch,
                          const struct Focal_GLTarget *target, int x0, int y0, int x1, int y1)
{
    const struct target_map map = target_map(batch, target);
    const struct FM_Rect *box = &target->box;
    const int l = max_i(0, (int)(map.ox + max_i(x0, box->left) * map.sx + 0.5f));
    const int r = min_i(map.width, (int)(map.ox + min_i(x1, box->right) * map.sx + 0.5f));
    const int b = max_i(map.bottom, (int)(map.oy - min_i(y1, box->bottom) * map.sy + 0.5f));
    const int t = min_i(map.top, (int)(map.oy - max_i(y0, box->top) * map.sy + 0.5f));
    gles_enable(GL_SCISSOR_TEST);
    if (r <= l || t <= b) return 0;
    gles_scissor(l, b, r - l, t - b);
    return 1;
}

/* The camera copies aligned runs from the active screen, band or layer target. */
static int capture_region(const struct Focal_LayerGL *batch, const struct Focal_GLTarget *target,
                           const struct FM_Rect *rect, unsigned int format,
                           struct capture *capture)
{
    const struct target_map map = target_map(batch, target);
    const int l = max_i(0, m_floor_i(map.ox + rect->left * map.sx));
    const int r = min_i(map.width, m_ceil_i(map.ox + rect->right * map.sx));
    const int b = max_i(map.bottom, m_floor_i(map.oy - rect->bottom * map.sy));
    const int t = min_i(map.top, m_ceil_i(map.oy - rect->top * map.sy));
    capture->w = capture->h = 0;
    if (r <= l || t <= b) return 0;
    capture->x = l & ~7;
    capture->y = map.bottom + ((b - map.bottom) & ~7);
    capture->w = min_i(map.width - capture->x, (r - capture->x + 7) & ~7);
    capture->h = min_i(map.top - capture->y, (t - capture->y + 7) & ~7);
    capture->origin_x = capture->x - map.ox;
    capture->origin_y = map.oy - capture->y;
    capture->scale_x = map.sx;
    capture->scale_y = map.sy;
    struct scratch_target *storage = &capture->storage;
    if (texture_storage(&storage->tex, &storage->w, &storage->h, capture->w, capture->h, GL_LINEAR, format))
        return -1;
    gles_copy_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, 0, capture->x, capture->y, capture->w, capture->h);
    return 1;
}

#if FOCAL_FLUID_LIVE_BACKDROP
static void release_live(struct effect_slot *slot)
{
    if (slot->live_pixels) slot->release(slot->live_pixels);
    if (slot->live_tex) gles_delete_textures(1, &slot->live_tex);
    if (slot->scratch[8].fbo) gles_delete_framebuffers(1, &slot->scratch[8].fbo);
    if (slot->scratch[8].tex) gles_delete_textures(1, &slot->scratch[8].tex);
    memset(&slot->scratch[8], 0, sizeof slot->scratch[8]);
    slot->live_pixels = 0;
    slot->live_tex = slot->live_revision = 0;
    slot->live_tw = slot->live_th = 0;
}

/* Keep the combined input separate from blur and saturation outputs. */
static int combine_live(struct effect_slot *slot, int x, int y, int w, int h,
                        int viewport_w, int viewport_h, int crop_w, int crop_h,
                        int quality_loss, unsigned int ui,
                        int ui_tw, int ui_th)
{
    if (!Focal_FluidLive_sample) return 0;
    const int limit = max_i(8, 128 * (100 - min_i(100, quality_loss)) / 100);
    const float scale = min_f(1.0f, (float)limit / max_i(crop_w, crop_h));
    const int ow = max_i(1, (int)(crop_w * scale + 0.5f));
    const int oh = max_i(1, (int)(crop_h * scale + 0.5f));
    const int key[8] = {x, y, w, h, viewport_w, viewport_h, ow, oh};
    const unsigned int revision = Focal_FluidLive_revision ? Focal_FluidLive_revision() : 0;
    const int reuse = revision && revision == slot->live_revision &&
        !memcmp(key, slot->live_key, sizeof key) && slot->live_tex;
    const int tw = max_i(slot->live_tw, next_pot(ow, 128));
    const int th = max_i(slot->live_th, next_pot(oh, 128));
    if (!reuse) {
        slot->live_revision = 0;
        if (!slot->live_pixels) slot->live_pixels = slot->allocate(128 * 128 * sizeof *slot->live_pixels);
        if (!slot->live_pixels) return -1;
        if (Focal_FluidLive_sample(x, y, w, h, viewport_w, viewport_h,
                                  slot->live_pixels, ow, oh) <= 0) return 0;
        gles_active_texture(GL_TEXTURE0);
        if (!slot->live_tex) create_texture(&slot->live_tex, GL_LINEAR);
        else gles_bind_texture(GL_TEXTURE_2D, slot->live_tex);
        if (!slot->live_tex) return -1;
        if (tw != slot->live_tw || th != slot->live_th) {
            gles_tex_image2d(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB,
                             GL_UNSIGNED_SHORT_5_6_5, 0);
            slot->live_tw = tw;
            slot->live_th = th;
        }
        gles_pixel_store(GL_UNPACK_ALIGNMENT, 1);
        gles_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, 0, ow, oh, GL_RGB,
                             GL_UNSIGNED_SHORT_5_6_5, slot->live_pixels);
        gles_pixel_store(GL_UNPACK_ALIGNMENT, 4);
        if (revision && Focal_FluidLive_revision && Focal_FluidLive_revision() == revision) {
            memcpy(slot->live_key, key, sizeof key);
            slot->live_revision = revision;
        }
    }
    w = crop_w; h = crop_h;
    if (ensure_scratch(slot, 8, w, h)) return -1;
    struct scratch_target *dst = &slot->scratch[8];
    reset_texture_units();
    gles_bind_texture(GL_TEXTURE_2D, slot->live_tex);
    gles_bind_framebuffer(GL_FRAMEBUFFER, dst->fbo);
    gles_viewport(0, 0, dst->w, dst->h);
    gles_disable(GL_SCISSOR_TEST);
    gles_matrix_mode(GL_PROJECTION);
    gles_load_identity();
    gles_ortho_float(0, (float)dst->w, 0, (float)dst->h, -1, 1);
    gles_matrix_mode(GL_MODELVIEW);
    gles_load_identity();
    gles_color_mask(1, 1, 1, 1);
    gles_color4_float(1, 1, 1, 1);
    gles_disable(GL_BLEND);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    bind_quad_attribs(slot, 0);
    struct effect_vertex v[4];
    unsigned short idx[6];
    unsigned int nv = 0, ni = 0;
    /* Provider rows run top to bottom; framebuffer texture rows run bottom to top. */
    append_quad(v, &nv, idx, &ni, 0, 0, w, h,
        0.5f / tw, ((float)oh - 0.5f) / th,
        ((float)ow - 0.5f) / tw, 0.5f / th, 0, 0, 0, 0);
    submit_effect_quads(slot, v, nv, idx, ni);
    gles_bind_texture(GL_TEXTURE_2D, ui);
    gles_enable(GL_BLEND);
    gles_blend_func_separate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    nv = ni = 0;
    append_quad(v, &nv, idx, &ni, 0, 0, w, h,
        0, 0, (float)w / ui_tw, (float)h / ui_th, 0, 0, 0, 0);
    submit_effect_quads(slot, v, nv, idx, ni);
    return 1;
}
#endif

/* Clip frame-wide grid lines to the submitted quad. */
struct lens_axis {
    float position, fraction;
};

static unsigned int lens_axis_points(struct lens_axis points[5], float lo, float hi,
                                     float start, float end, unsigned int divisions, unsigned int quality)
{
    if (hi <= lo || end <= start) return 0;
    unsigned int count = 0;
    for (unsigned int i = 0; i <= divisions; ++i) {
        float position = Focal_LayerGL_gridPoint(start, end, i, divisions, quality);
        if (i == 0) position = lo;
        else if (i == divisions) position = hi;
        else if (position <= lo || position >= hi) continue;
        points[count++] = (struct lens_axis){position, (position - lo) / (hi - lo)};
    }
    return count;
}

struct lens {
    const short *box;
    const struct Focal_BackdropCorners *corners;
    unsigned int strength, quality;
    float u_per_pixel, v_per_pixel;
};

static unsigned int lens_grid(const struct effect_vertex quad[4], const struct lens *lens,
                              struct effect_vertex *vertices, unsigned int first,
                              unsigned short *indices, unsigned int *count)
{
    if (!lens->strength) {
        memcpy(vertices + first, quad, 4 * sizeof *quad);
        for (unsigned int i = 0; i < 6; ++i) indices[(*count)++] = first + quad_indices[i];
        return 4;
    }
    struct lens_axis xs[5], ys[5];
    const struct effect_vertex *lo = &quad[0], *hi = &quad[2];
    const unsigned int n = Focal_LayerGL_refractionDivisions(lens->quality);
    const unsigned int cols = lens_axis_points(xs, lo->x, hi->x, lens->box[0], lens->box[2], n, lens->quality);
    const unsigned int rows = lens_axis_points(ys, lo->y, hi->y, lens->box[1], lens->box[3], n, lens->quality);
    for (unsigned int y = 0; y < rows; ++y) {
        for (unsigned int x = 0; x < cols; ++x) {
            const struct lens_axis h = xs[x], v = ys[y];
            const unsigned int i = first + y * cols + x;
            float dx, dy;
            Focal_LayerGL_refractionOffset(lens->box, lens->corners, lens->strength, lens->quality,
                                            h.position, v.position, &dx, &dy);
            vertices[i] = (struct effect_vertex){
                h.position, v.position,
                lo->u0 + h.fraction * (hi->u0 - lo->u0) + dx * lens->u_per_pixel,
                lo->v0 + v.fraction * (hi->v0 - lo->v0) - dy * lens->v_per_pixel,
                lo->u1 + h.fraction * (hi->u1 - lo->u1),
                lo->v1 + v.fraction * (hi->v1 - lo->v1),
            };
            if (x && y) {
                const unsigned short cell[] = {i - cols - 1, i - cols, i, i - cols - 1, i, i - 1};
                memcpy(indices + *count, cell, sizeof cell);
                *count += 6;
            }
        }
    }
    return cols * rows;
}

struct lens_batch {
    struct effect_slot *slot;
    struct lens lens;
    struct effect_vertex vertices[MAX_EFFECT_VERTS];
    uint32_t paint[MAX_EFFECT_VERTS];
    unsigned short indices[MAX_EFFECT_INDICES];
    unsigned int vertex_count, index_count;
    const struct Focal_EffectsFadeProfile *fade;
    float opacity;
};

static void submit_lens(struct lens_batch *batch)
{
    if (!batch->index_count) return;
    if (batch->fade) {
        const unsigned int offset = MAX_EFFECT_VERTS * sizeof(struct effect_vertex);
        gles_buffer_sub_data(GL_ARRAY_BUFFER, offset, batch->vertex_count * sizeof batch->paint[0], batch->paint);
    }
    submit_effect_quads(batch->slot, batch->vertices, batch->vertex_count, batch->indices, batch->index_count);
    batch->vertex_count = batch->index_count = 0;
}

static void add_lens_quad(struct lens_batch *batch, const struct effect_vertex quad[4])
{
    if (batch->vertex_count + 25 > MAX_EFFECT_VERTS || batch->index_count + 96 > MAX_EFFECT_INDICES)
        submit_lens(batch);
    const unsigned int first = batch->vertex_count;
    batch->vertex_count += lens_grid(quad, &batch->lens, batch->vertices, first,
                                      batch->indices, &batch->index_count);
    if (batch->fade) {
        for (unsigned int i = first; i < batch->vertex_count; ++i) {
            const struct effect_vertex *v = &batch->vertices[i];
            const float coverage = Focal_Effects_fadeOpacity(batch->fade, v->x, v->y);
            const uint32_t alpha = clamp_f(coverage * batch->opacity, 0, 1) * 255 + 0.5f;
            batch->paint[i] = alpha * 0x01010101u;
        }
    }
}

/* Single-pane path and the live-grid probe share the same lens geometry. */
static void submit_backdrop(struct effect_slot *slot, const struct effect_vertex *v,
                            unsigned int nv, const unsigned short *indices, unsigned int ni,
                            unsigned int strength, unsigned int quality, const short *box,
                            const struct Focal_BackdropCorners *corners, float u, float y)
{
    if (!strength) {
        submit_effect_quads(slot, v, nv, indices, ni);
        return;
    }
    struct lens_batch batch = {.slot = slot, .lens = {box, corners, strength, quality, u, y}};
    for (unsigned int i = 0; i + 3 < nv; i += 4) add_lens_quad(&batch, v + i);
    submit_lens(&batch);
}

/* The filter supplies its usual integer cuts. Keep the original float
 * extent and UVs on the pane so its fractional edge still antialiases. */
struct split_lens {
    struct lens_batch *batch;
    const struct effect_vertex *quad;
};

static int add_split_quad(void *context, const struct Focal_LayerGLVertex cell[4])
{
    struct split_lens *split = context;
    const struct effect_vertex *a = split->quad, *b = a + 2;
    const float l = max_f(a->x, cell[0].x), r = min_f(b->x, cell[2].x);
    const float t = max_f(a->y, cell[0].y), h = min_f(b->y, cell[2].y);
    if (r <= l || h <= t) return 0;
    struct effect_vertex quad[4];
    for (unsigned int i = 0; i < 4; ++i) {
        const float x = i == 1 || i == 2 ? r : l, y = i >= 2 ? h : t;
        const float u = (x - a->x) / (b->x - a->x), v = (y - a->y) / (b->y - a->y);
        quad[i] = (struct effect_vertex){x, y, a->u0 + u * (b->u0 - a->u0), a->v0 + v * (b->v0 - a->v0),
                                            a->u1 + u * (b->u1 - a->u1), a->v1 + v * (b->v1 - a->v1)};
    }
    add_lens_quad(split->batch, quad);
    return 0;
}

static int add_backdrop(struct lens_batch *batch, const struct Focal_LayerGLCustomFrame *frame,
                        const struct effect_vertex quad[4])
{
    if (!batch->fade) {
        add_lens_quad(batch, quad);
        return 0;
    }
    const short l = m_floor_i(quad[0].x), t = m_floor_i(quad[0].y);
    const short r = m_ceil_i(quad[2].x), b = m_ceil_i(quad[2].y);
    const struct Focal_LayerGLVertex extent[] = {
        {.x = l, .y = t, .paint = UINT32_MAX}, {.x = r, .y = t, .paint = UINT32_MAX},
        {.x = r, .y = b, .paint = UINT32_MAX}, {.x = l, .y = b, .paint = UINT32_MAX},
    };
    struct split_lens split = {batch, quad};
    return Focal_LayerGL_splitQuad(frame, extent, add_split_quad, &split);
}

static int draw_mesh_geometry(struct effect_slot *slot,
                              const struct Focal_LayerGLCustomFrame *frame, int mask)
{
    if (!slot->mesh) slot->mesh = slot->allocate(sizeof *slot->mesh);
    if (!slot->mesh) return -1;
    struct Focal_EffectsMeshGeometry geometry = {
        .vertices = slot->mesh->vertices, .indices = slot->mesh->indices,
    };
    if (Focal_Effects_meshGeometry(frame, &geometry)) return -1;
    if (!geometry.index_count) return 0;
    if (!slot->mesh_buffers[0] || !slot->mesh_buffers[1]) {
        gles_gen_buffers(2, slot->mesh_buffers);
        if (!slot->mesh_buffers[0] || !slot->mesh_buffers[1]) {
            gles_delete_buffers(2, slot->mesh_buffers);
            slot->mesh_buffers[0] = slot->mesh_buffers[1] = 0;
            return -1;
        }
        gles_bind_buffer(GL_ARRAY_BUFFER, slot->mesh_buffers[0]);
        gles_buffer_data(GL_ARRAY_BUFFER, sizeof slot->mesh->vertices, 0, GL_DYNAMIC_DRAW);
        gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, slot->mesh_buffers[1]);
        gles_buffer_data(GL_ELEMENT_ARRAY_BUFFER, sizeof slot->mesh->indices, 0, GL_DYNAMIC_DRAW);
    } else {
        gles_bind_buffer(GL_ARRAY_BUFFER, slot->mesh_buffers[0]);
        gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, slot->mesh_buffers[1]);
    }
    gles_buffer_sub_data(GL_ARRAY_BUFFER, 0, geometry.vertex_count * sizeof *geometry.vertices, geometry.vertices);
    gles_buffer_sub_data(GL_ELEMENT_ARRAY_BUFFER, 0, geometry.index_count * sizeof *geometry.indices, geometry.indices);

    gles_active_texture(GL_TEXTURE0);
    gles_disable(GL_TEXTURE_2D);
    gles_enable(GL_BLEND);
    gles_blend_equation(GL_FUNC_ADD);
    gles_blend_func_separate(mask ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                                GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gles_client_active_texture(GL_TEXTURE0);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable_client_state(GL_COLOR_ARRAY);
    gles_vertex_pointer(2, GL_SHORT, sizeof(struct Focal_LayerGLVertex),
        (const void *)__builtin_offsetof(struct Focal_LayerGLVertex, x));
    gles_color_pointer(4, GL_UNSIGNED_BYTE, sizeof(struct Focal_LayerGLVertex),
        (const void *)__builtin_offsetof(struct Focal_LayerGLVertex, rgba));
    gles_matrix_mode(GL_MODELVIEW);
    gles_load_identity();
    gles_scale_float(1.0f / FOCAL_DL_SUBPIXEL, 1.0f / FOCAL_DL_SUBPIXEL, 1.0f);
    gles_draw_elements(GL_TRIANGLES, (int)geometry.index_count, GL_UNSIGNED_SHORT, 0);
    gles_load_identity();
    return 1;
}

static int draw_group_coverage(struct effect_slot *slot, const struct Focal_LayerGLCustomFrame *frame,
                               const struct Focal_GLTarget *target, const struct FM_Rect *clip)
{
    struct Focal_LayerGL *batch = frame->batch;
    const unsigned int end = Focal_Effects_backdropEndSpan(batch, frame->span);
    const int width = clip->right - clip->left, height = clip->bottom - clip->top;
    if (ensure_scratch(slot, 4, width, height)) return -1;
    const struct scratch_target *image = &slot->scratch[4];
    const struct Focal_GLTarget mask = {image->fbo, {
        clip->left, clip->top, clip->left + image->w, clip->top + image->h,
    }};
    restore_target(batch, &mask);
    gles_disable(GL_SCISSOR_TEST);
    gles_clear_color_float(0, 0, 0, 0);
    gles_clear(GL_COLOR_BUFFER_BIT);
    reset_texture_units();
    gles_enable(GL_BLEND);
    gles_blend_func_separate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gles_color4_float(1, 1, 1, 1);

    int explicit_mask = 0;
    for (unsigned int i = frame->span + 1; i < end && !explicit_mask; ++i) {
        uint32_t flags;
        explicit_mask = Focal_Effects_meshFrame(batch, i, &flags) && (flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK);
    }
    int texture = -1, result = 0;
    for (unsigned int i = frame->span + 1; i < end; ++i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[i];
        const struct Focal_LayerGLCustomFrame *mesh = 0;
        const short *scissor;
        if (span->texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) {
            uint32_t flags;
            mesh = Focal_Effects_meshFrame(batch, i, &flags);
            if (!mesh || explicit_mask != !!(flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK)) continue;
            scissor = mesh->scissor;
        } else {
            if (explicit_mask) continue;
            scissor = span->clip;
        }
        if (!set_rt_scissor(0, &mask, max_i(clip->left, scissor[0]), max_i(clip->top, scissor[1]),
                           min_i(clip->right, scissor[2]), min_i(clip->bottom, scissor[3]))) continue;
        if (mesh) {
            if (draw_mesh_geometry(slot, mesh, 1) < 0) {
                result = -1;
                break;
            }
            texture = -1;
            continue;
        }
        if (texture != span->texture) {
            unsigned int size;
            const unsigned int atlas = Focal_LayerGL_texture(batch, span->texture, &size);
            if (!atlas) continue;
            bind_texture(GL_TEXTURE0, atlas, GL_MODULATE);
            if (texture < 0) {
                gles_bind_buffer(GL_ARRAY_BUFFER, batch->buffers[0]);
                gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, batch->buffers[1]);
                gles_vertex_pointer(2, GL_SHORT, sizeof(struct Focal_LayerGLVertex), 0);
                gles_tex_coord_pointer(2, GL_SHORT, sizeof(struct Focal_LayerGLVertex),
                    (const void *)__builtin_offsetof(struct Focal_LayerGLVertex, u));
                gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
                gles_disable_client_state(GL_COLOR_ARRAY);
            }
            texture = span->texture;
            gles_matrix_mode(GL_TEXTURE);
            gles_load_identity();
            gles_scale_float(1.0f / size, 1.0f / size, 1);
            gles_matrix_mode(GL_MODELVIEW);
        }
        gles_draw_elements(GL_TRIANGLES, span->count * 6, GL_UNSIGNED_SHORT,
            (const void *)(uintptr_t)(span->first * 6u * sizeof(unsigned short)));
    }
    restore_target(batch, target);
    reset_texture_units();
    return result;
}

static void backdrop_quad(struct effect_vertex quad[4], const struct capture *capture,
                          const struct scratch_target *color, float l, float t, float r, float b,
                          float u0, float v0, float u1, float v1)
{
    const float ul = (l * capture->scale_x - capture->origin_x) / color->w;
    const float ur = (r * capture->scale_x - capture->origin_x) / color->w;
    const float vt = (capture->origin_y - t * capture->scale_y) / color->h;
    const float vb = (capture->origin_y - b * capture->scale_y) / color->h;
    quad[0] = (struct effect_vertex){l, t, ul, vt, u0, v0};
    quad[1] = (struct effect_vertex){r, t, ur, vt, u1, v0};
    quad[2] = (struct effect_vertex){r, b, ur, vb, u1, v1};
    quad[3] = (struct effect_vertex){l, b, ul, vb, u0, v1};
}

static int draw_backdrop(struct effect_slot *slot, const struct Focal_LayerGLCustomFrame *custom,
                         const struct Focal_EffectsBackdropFrame *frame,
                         const struct Focal_GLTarget *target)
{
    struct Focal_LayerGL *batch = custom->batch;
    const struct FM_Rect *bound = &batch->drawn_bound;
    const int is_group = frame->kind == FOCAL_EFFECTS_BACKDROP_GROUP;
    const int dx0 = max_i(max_i(frame->box[0], frame->scissor[0]), bound->left);
    const int dy0 = max_i(max_i(frame->box[1], frame->scissor[1]), bound->top);
    const int dx1 = min_i(min_i(frame->box[2], frame->scissor[2]), bound->right);
    const int dy1 = min_i(min_i(frame->box[3], frame->scissor[3]), bound->bottom);
    if (dx1 <= dx0 || dy1 <= dy0 || frame->opacity <= 0.0f) return 0;

    const float sigma = (float)((frame->param >> 8) & 255u) * 0.25f;
    const float saturation = (float)((frame->param >> 16) & 255u) / 16.0f;
    int pad = sigma > 0.0f ? m_ceil_i(sigma * 2.5f) + 2 : 0;
    pad += frame->refraction;

    /* An opaque RGB canvas can copy straight into an RGB texture. Keep
     * RGBA scratch separate for offscreen targets and blur passes. */
    const int opaque = !target->framebuffer && batch->opaque_default_framebuffer;
    struct scratch_target *storage = opaque ? &slot->opaque_capture : &slot->scratch[5];
    const unsigned int format = opaque ? GL_RGB : GL_RGBA;
    struct capture capture = {.storage = *storage};
    const struct FM_Rect region = {dx0 - pad, dy0 - pad, dx1 + pad, dy1 + pad};
    int got = capture_region(batch, target, &region, format, &capture);
    *storage = capture.storage;
    if (got <= 0) return got;
    unsigned int src_tex = storage->tex;
    int src_tw = storage->w, src_th = storage->h;
    const int cap_w = capture.w, cap_h = capture.h;
    const float sx = capture.scale_x, sy = capture.scale_y;

#if FOCAL_FLUID_LIVE_BACKDROP
    int live = 0;
    if (!target->framebuffer) {
        const float cap_px0 = capture.origin_x, origin_y_top = capture.origin_y;
        const int width = target->box.right;
        const int height = target->box.bottom;
        const int lx0 = max_i(0, m_floor_i((float)cap_px0 / sx));
        const int lx1 = min_i(width, m_ceil_i((float)(cap_px0 + cap_w) / sx));
        const int ly0 = max_i(0, m_floor_i((origin_y_top - cap_h) / sy));
        const int ly1 = min_i(height, m_ceil_i(origin_y_top / sy));
        if (lx1 > lx0 && ly1 > ly0)
            live = combine_live(slot, lx0, ly0, lx1 - lx0, ly1 - ly0,
                width, height, cap_w, cap_h,
                (int)(frame->param & 127u), src_tex, src_tw, src_th);
        if (live < 0) {
            release_live(slot);
            restore_target(batch, target);
            reset_texture_units();
            live = 0;
        }
        if (live) {
            src_tex = slot->scratch[8].tex;
            src_tw = slot->scratch[8].w;
            src_th = slot->scratch[8].h;
        }
    }
#endif
    int blur_w = cap_w, blur_h = cap_h;
    int blur_idx = run_blur_pyramid(slot, src_tex, cap_w, cap_h, src_tw, src_th,
        sigma * sx, sigma * sy, 1, &blur_w, &blur_h);
    /* The unfiltered path can still inherit the atlas texture matrix. */
    if (blur_idx < 0) reset_texture_units();

    const struct scratch_target input = blur_idx >= 0 ? slot->scratch[blur_idx] :
        (struct scratch_target){.tex = src_tex, .w = src_tw, .h = src_th};
    const struct scratch_target color = saturate(slot, input, cap_w, cap_h, saturation);
    const struct FM_Rect clip = {dx0, dy0, dx1, dy1};
    if (is_group) {
        if (draw_group_coverage(slot, custom, target, &clip)) {
            restore_target(batch, target);
            return -1;
        }
    } else restore_target(batch, target);
    if (!set_rt_scissor(batch, target, dx0, dy0, dx1, dy1)) return 0;

    const float l = is_group ? dx0 : frame->box[0] + frame->edge_offset[0];
    const float t = is_group ? dy0 : frame->box[1] + frame->edge_offset[1];
    const float r = is_group ? dx1 : frame->box[2] + frame->edge_offset[2];
    const float b = is_group ? dy1 : frame->box[3] + frame->edge_offset[3];
    if (r <= l || b <= t) return 0;

    unsigned int masks[4] = {0};
    struct effect_vertex quads[4][4];
    unsigned int n = 1;
    if (is_group) {
        const struct scratch_target *mask = &slot->scratch[4];
        masks[0] = mask->tex;
        backdrop_quad(quads[0], &capture, &color, l, t, r, b, 0, 1,
                      (r - l) / mask->w, 1 - (b - t) / mask->h);
    } else {
        int square = sx == 1 && sy == 1;
        for (unsigned int c = 0; c < 4; ++c)
            square &= frame->corners.x[c] == 0 && frame->edge_offset[c] == 0;
        if (square) backdrop_quad(quads[0], &capture, &color, l, t, r, b, 0, 0, 0, 0);
        else {
            n = 4;
            for (unsigned int c = 0; c < 4; ++c) {
                const int right = c & 1, bottom = c & 2;
                const float rx = frame->corners.x[c] * sx, ry = frame->corners.y[c] * sy;
                const struct mask_entry *mask = backdrop_mask(slot, rx, ry);
                if (!mask) return -1;
                masks[c] = mask->tex;
                const float x0 = right ? (l + r) * 0.5f : l - 0.5f / sx;
                const float x1 = right ? r + 0.5f / sx : (l + r) * 0.5f;
                const float y0 = bottom ? (t + b) * 0.5f : t - 0.5f / sy;
                const float y1 = bottom ? b + 0.5f / sy : (t + b) * 0.5f;
                backdrop_quad(quads[c], &capture, &color, x0, y0, x1, y1,
                    backdrop_mask_uv((right ? r - x0 : x0 - l) * sx, rx, mask->w),
                    backdrop_mask_uv((bottom ? b - y0 : y0 - t) * sy, ry, mask->h),
                    backdrop_mask_uv((right ? r - x1 : x1 - l) * sx, rx, mask->w),
                    backdrop_mask_uv((bottom ? b - y1 : y1 - t) * sy, ry, mask->h));
            }
        }
    }

    const struct Focal_EffectsFadeProfile *fade = Focal_Effects_fadeProfile(custom);
    if (!Focal_Effects_fadeIntersects(fade, dx0, dy0, dx1, dy1)) fade = 0;
    const float opacity = clamp_f(frame->opacity, 0, 1);
    const struct lens refraction = {frame->box, is_group ? 0 : &frame->corners, frame->refraction,
                                    frame->param & 255u, sx / color.w, sy / color.h};
    gles_enable(GL_BLEND);
    gles_blend_func_separate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gles_color4_float(opacity, opacity, opacity, opacity);
    bind_texture(GL_TEXTURE0, color.tex, GL_MODULATE);
    if (masks[0]) mask_stage(masks[0], !is_group);
    bind_quad_attribs(slot, masks[0] != 0);
    if (!fade && n == 1) {
        submit_backdrop(slot, quads[0], 4, quad_indices, 6, refraction.strength,
                         refraction.quality, refraction.box, refraction.corners,
                         refraction.u_per_pixel, refraction.v_per_pixel);
        return 0;
    }
    struct lens_batch lens = {.slot = slot, .opacity = opacity, .fade = fade, .lens = refraction};
    if (fade) {
        gles_enable_client_state(GL_COLOR_ARRAY);
        gles_color_pointer(4, GL_UNSIGNED_BYTE, 0,
                           (const void *)(MAX_EFFECT_VERTS * sizeof(struct effect_vertex)));
    }
    for (unsigned int c = 0; c < n; ++c) {
        if (c && masks[c] != masks[c - 1]) {
            submit_lens(&lens);
            gles_bind_texture(GL_TEXTURE_2D, masks[c]);
        }
        if (add_backdrop(&lens, custom, quads[c])) return -1;
    }
    submit_lens(&lens);
    return 0;
}

static int begin_corner(struct effect_slot *slot, const struct Focal_LayerGL *batch,
                        const struct Focal_LayerGLCornerClip *corner,
                        const struct FM_Rect *bound, const struct Focal_GLTarget *target)
{
    if (slot->corner_depth >= FOCAL_LAYER_GL_LAYER_DEPTH) return -1;
    struct corner_frame *cf = &slot->corner_stack[slot->corner_depth++];
    cf->corner = *corner;
    for (unsigned int i = 0; i < 2; ++i) cf->strips[i].capture.w = 0;
    const int x0 = max_i(corner->clip[0], bound->left);
    const int y0 = max_i(corner->clip[1], bound->top);
    const int x1 = min_i(corner->clip[2], bound->right);
    const int y1 = min_i(corner->clip[3], bound->bottom);
    if (x1 <= x0 || y1 <= y0) return 0;

    struct Focal_BackdropCorners radii;
    Focal_Effects_cornerRadii(corner, &radii);
    const float top_r = max_f(radii.y[0], radii.y[1]), bottom_r = max_f(radii.y[2], radii.y[3]);
    const int top = top_r > 0 ? min_i(y1, m_ceil_i(corner->box[1] + top_r)) : y0;
    const int bottom = bottom_r > 0 ? max_i(y0, m_floor_i(corner->box[3] - bottom_r)) : y1;
    const int overlap = top >= bottom && top > y0 && bottom < y1;
    cf->strips[0].clip = (struct FM_Rect){x0, y0, x1, overlap ? y1 : top};
    cf->strips[1].clip = (struct FM_Rect){x0, overlap ? y1 : bottom, x1, y1};
    for (unsigned int i = 0; i < 2; ++i) {
        struct corner_strip *strip = &cf->strips[i];
        if (strip->clip.top >= strip->clip.bottom) continue;
        if (capture_region(batch, target, &strip->clip, GL_RGBA, &strip->capture) < 0) return -1;
    }
    return 0;
}

static int end_corner(struct effect_slot *slot, const struct Focal_LayerGL *batch,
                      const struct FM_Rect *bound, const struct Focal_GLTarget *target)
{
    if (slot->corner_depth <= 0) return 0;
    struct corner_frame *cf = &slot->corner_stack[--slot->corner_depth];
    if (!cf->strips[0].capture.w && !cf->strips[1].capture.w) return 0;

    const struct Focal_LayerGLCornerClip *c = &cf->corner;
    struct Focal_BackdropCorners radii;
    Focal_Effects_cornerRadii(c, &radii);
    const float *rxs = radii.x, *rys = radii.y;
    const float power = Focal_CornerMask_power(c->exponent);
    const int concave = c->exponent < 0.0f;
    static const unsigned short qidx[6] = {0, 1, 2, 0, 2, 3};

    reset_texture_units();
    gles_enable(GL_BLEND);
    gles_color4_float(1.0f, 1.0f, 1.0f, 1.0f);

    for (int s = 0; s < 2; ++s) {
        const struct corner_strip *st = &cf->strips[s];
        const struct capture *capture = &st->capture;
        if (!capture->w || !capture->h) continue;
        const float u_scale = 1.0f / capture->storage.w, v_scale = 1.0f / capture->storage.h;
        const int sclip_x0 = max_i(st->clip.left, bound->left);
        const int sclip_y0 = max_i(st->clip.top, bound->top);
        const int sclip_x1 = min_i(st->clip.right, bound->right);
        const int sclip_y1 = min_i(st->clip.bottom, bound->bottom);
        if (!set_rt_scissor(batch, target, sclip_x0, sclip_y0, sclip_x1, sclip_y1)) continue;

        for (int i = 0; i < 4; ++i) {
            if (rxs[i] <= 0.0f || rys[i] <= 0.0f) continue;
            const int right = (i & 1) != 0, bottom = (i & 2) != 0;
            const float qx0 = right ? (float)c->box[2] - rxs[i] : (float)c->box[0];
            const float qx1 = right ? (float)c->box[2] : (float)c->box[0] + rxs[i];
            const float qy0 = bottom ? (float)c->box[3] - rys[i] : (float)c->box[1];
            const float qy1 = bottom ? (float)c->box[3] : (float)c->box[1] + rys[i];
            if (qx1 <= (float)sclip_x0 || qx0 >= (float)sclip_x1 ||
                qy1 <= (float)sclip_y0 || qy0 >= (float)sclip_y1)
                continue;

            float umin = 0.0f, vmin = 0.0f, umax = 1.0f, vmax = 1.0f;
            unsigned int mtex = get_corner_mask(slot, rxs[i] * capture->scale_x, rys[i] * capture->scale_y,
                power, concave, &umin, &vmin, &umax, &vmax);
            if (!mtex) continue;

            const float mu0 = right ? umax : umin, mu1 = right ? umin : umax;
            const float mv0 = bottom ? vmax : vmin, mv1 = bottom ? vmin : vmax;
            const float su0 = (qx0 * capture->scale_x - capture->origin_x) * u_scale;
            const float su1 = (qx1 * capture->scale_x - capture->origin_x) * u_scale;
            const float sv0 = (capture->origin_y - qy0 * capture->scale_y) * v_scale;
            const float sv1 = (capture->origin_y - qy1 * capture->scale_y) * v_scale;
            struct effect_vertex cv[4] = {
                {qx0, qy0, mu0, mv0, su0, sv0},
                {qx1, qy0, mu1, mv0, su1, sv0},
                {qx1, qy1, mu1, mv1, su1, sv1},
                {qx0, qy1, mu0, mv1, su0, sv1},
            };
            const int opaque = !target->framebuffer && batch->opaque_default_framebuffer;
            if (!opaque) {
                reset_texture_units();
                bind_texture(GL_TEXTURE0, mtex, GL_REPLACE);
                gles_blend_func_separate(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
                bind_quad_attribs(slot, 0);
                submit_effect_quads(slot, cv, 4, qidx, 6);
            }
            const struct effect_vertex restore[] = {
                {qx0, qy0, su0, sv0, mu0, mv0},
                {qx1, qy0, su1, sv0, mu1, mv0},
                {qx1, qy1, su1, sv1, mu1, mv1},
                {qx0, qy1, su0, sv1, mu0, mv1},
            };
            bind_texture(GL_TEXTURE0, capture->storage.tex, GL_REPLACE);
            mask_stage(mtex, 0);
            /* For an opaque capture, the masked alpha equals the restore coverage. */
            const unsigned int dst = opaque ? GL_ONE_MINUS_SRC_ALPHA : GL_ONE;
            gles_blend_func_separate(GL_ONE, dst, GL_ONE, dst);
            bind_quad_attribs(slot, 1);
            submit_effect_quads(slot, restore, 4, qidx, 6);
        }
    }
    reset_texture_units();
    return 0;
}

static int begin_blur(struct effect_slot *slot, const struct Focal_LayerGLCustomFrame *frame)
{
    struct Focal_LayerGL *batch = frame->batch;
    const struct FM_Rect *bound = &batch->drawn_bound;
    if (slot->blur_depth >= FOCAL_LAYER_GL_LAYER_DEPTH) return -1;
    struct blur_frame *bf = &slot->blur_stack[slot->blur_depth++];
    bf->active = 0;
    struct Focal_EffectsBlur blur;
    if (frame->payload_size != sizeof blur || !frame->payload) return -1;
    memcpy(&blur, frame->payload, sizeof blur);
    if (blur.opacity <= 0.0f) return 0;

    const struct FM_Rect content = Focal_Effects_contentBounds(frame);
    if (content.right <= content.left || content.bottom <= content.top) return 0;

    const float sigma = max_f(blur.sigma_x, blur.sigma_y);
    const int pad = sigma > 0.0f ? m_ceil_i(sigma * 2.5f) + 2 : 0;
    const int cx0 = max_i(blur.clip[0], bound->left);
    const int cy0 = max_i(blur.clip[1], bound->top);
    const int cx1 = min_i(blur.clip[2], bound->right);
    const int cy1 = min_i(blur.clip[3], bound->bottom);
    const int fx0 = max_i(cx0, content.left - pad);
    const int fy0 = max_i(cy0, content.top - pad);
    const int fx1 = min_i(cx1, content.right + pad);
    const int fy1 = min_i(cy1, content.bottom + pad);
    if (fx1 <= fx0 || fy1 <= fy0) return 0;

    const int cw_a = min_i(MAX_GL_FBO_SIZE - 2, (fx1 - fx0 + 7) & ~7);
    const int ch_a = min_i(MAX_GL_FBO_SIZE - 2, (fy1 - fy0 + 7) & ~7);
    unsigned int parent = batch->target ? batch->target->framebuffer : 0;
    if (target_storage(&bf->surface, cw_a + 2, ch_a + 2, GL_LINEAR)) {
        gles_bind_framebuffer(GL_FRAMEBUFFER, parent);
        return -1;
    }
    const int pw = bf->surface.w, ph = bf->surface.h;
    const struct FM_Rect box = {fx0 - 1, fy0 - 1, fx0 - 1 + pw, fy0 - 1 + ph};
    if (Focal_LayerGL_pushTarget(batch, bf->surface.fbo, &box)) {
        gles_bind_framebuffer(GL_FRAMEBUFFER, parent);
        return -1;
    }
    bf->fx0 = fx0;
    bf->fy0 = fy0;
    bf->cw = cw_a;
    bf->ch = ch_a;
    for (int i = 0; i < 4; ++i) bf->clip[i] = blur.clip[i];
    bf->sigma_x = blur.sigma_x;
    bf->sigma_y = blur.sigma_y;
    bf->opacity = blur.opacity;
    bf->active = 1;

    gles_viewport(0, 0, pw, ph);
    gles_disable(GL_SCISSOR_TEST);
    gles_color_mask(1, 1, 1, 1);
    gles_clear_color_float(0.0f, 0.0f, 0.0f, 0.0f);
    gles_clear(GL_COLOR_BUFFER_BIT);
    return 0;
}

static int end_blur(struct effect_slot *slot, struct Focal_LayerGL *batch,
                    const struct Focal_GLTarget *screen)
{
    const struct FM_Rect *bound = &batch->drawn_bound;
    if (slot->blur_depth <= 0) return 0;
    struct blur_frame *bf = &slot->blur_stack[--slot->blur_depth];
    if (!bf->active) return 0;
    bf->active = 0;

    const int cw_a = bf->cw, ch_a = bf->ch;
    struct sample_region result = {&bf->surface, 1, bf->surface.h - 1 - ch_a, cw_a, ch_a};
    const int filtered = filter_region(slot, &result, bf->sigma_x, bf->sigma_y, 0);
    Focal_LayerGL_popTarget(batch);
    if (filtered < 0) return -1;
    const struct Focal_GLTarget *target = batch->target;
    if (!target) target = screen;
    set_target_viewport(batch, target);
    reset_texture_units();
    if (!set_rt_scissor(batch, target,
            max_i(bf->clip[0], bound->left), max_i(bf->clip[1], bound->top),
            min_i(bf->clip[2], bound->right), min_i(bf->clip[3], bound->bottom))) {
        return 0;
    }

    gles_enable(GL_BLEND);
    gles_blend_equation(GL_FUNC_ADD);
    gles_blend_func_separate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gles_active_texture(GL_TEXTURE0);
    gles_bind_texture(GL_TEXTURE_2D, result.image->tex);
    const float op = clamp_f(bf->opacity, 0.0f, 1.0f);
    gles_color4_float(op, op, op, op);

    const float u_left = (float)result.x / result.image->w;
    const float u_right = (float)(result.x + cw_a) / result.image->w;
    const float v_bot = (float)result.y / result.image->h;
    const float v_top = (float)(result.y + ch_a) / result.image->h;
    struct effect_vertex qv[4] = {
        {(float)bf->fx0, (float)bf->fy0, u_left, v_top, 0.0f, 0.0f},
        {(float)(bf->fx0 + cw_a), (float)bf->fy0, u_right, v_top, 1.0f, 0.0f},
        {(float)(bf->fx0 + cw_a), (float)(bf->fy0 + ch_a), u_right, v_bot, 1.0f, 1.0f},
        {(float)bf->fx0, (float)(bf->fy0 + ch_a), u_left, v_bot, 0.0f, 1.0f},
    };
    static const unsigned short qidx[6] = {0, 1, 2, 0, 2, 3};
    bind_quad_attribs(slot, 0);
    submit_effect_quads(slot, qv, 4, qidx, 6);
    return 0;
}

static int draw_mesh(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    struct Focal_LayerGL *batch = frame->batch;
    uint32_t flags;
    if (!Focal_Effects_meshFrame(batch, frame->span, &flags) ||
        (flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK)) return 0;
    struct effect_slot *slot = get_slot(batch, Focal_Effects_drawers.mesh);
    if (!slot) return -1;
    const struct Focal_GLTarget screen = {.box = {0, 0, frame->width, frame->height}};
    const struct Focal_GLTarget *target = batch->target;
    if (!target) target = &screen;
    const short *clip = frame->scissor;
    if (!set_rt_scissor(batch, target, clip[0], clip[1], clip[2], clip[3])) return 0;
    const int result = draw_mesh_geometry(slot, frame, 0);
    if (result > 0) {
        ++Focal_LayerGLWorkload.draw_calls;
        Focal_LayerGLWorkload.blended_pixels += (unsigned int)((clip[2] - clip[0]) * (clip[3] - clip[1]));
    }
    return result < 0 ? -1 : 0;
}

static void retire_mesh(const void *owner)
{
    struct effect_slot *slot = find_slot(owner);
    if (!slot) return;
    if (slot->mesh_buffers[0] || slot->mesh_buffers[1]) gles_delete_buffers(2, slot->mesh_buffers);
    slot->mesh_buffers[0] = slot->mesh_buffers[1] = 0;
    if (slot->mesh) slot->release(slot->mesh);
    slot->mesh = 0;
}

static int draw_backdrop_item(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    struct Focal_EffectsBackdropFrame material;
    struct Focal_LayerGL *batch = frame->batch;
    if (Focal_Effects_resolveBackdrop(frame, &material)) return -1;
    if (material.kind == FOCAL_EFFECTS_BACKDROP_END || material.opacity <= 0) return 0;
    const int blur = (material.param >> 8) & 255u, saturation = (material.param >> 16) & 255u;
    if (!material.refraction && !blur && saturation == 16) {
#if FOCAL_FLUID_LIVE_BACKDROP
        if (batch->target || !Focal_FluidLive_sample) return 0;
#else
        return 0;
#endif
    }
    struct effect_slot *slot = get_slot(batch, Focal_Effects_drawers.backdrop);
    if (!slot) return -1;
    if (ensure_quad_buffers(slot)) return -1;
    const struct Focal_GLTarget screen = {.box = {0, 0, frame->width, frame->height}};
    const struct Focal_GLTarget *target = batch->target;
    return draw_backdrop(slot, frame, &material, target ? target : &screen);
}

static int draw_corner_item(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    struct Focal_LayerGL *batch = frame->batch;
    struct effect_slot *slot = get_slot(batch, Focal_Effects_drawers.corner);
    if (!slot) return -1;
    if (ensure_quad_buffers(slot)) return -1;
    const struct Focal_GLTarget screen = {.box = {0, 0, frame->width, frame->height}};
    const struct Focal_GLTarget *target = batch->target;
    if (!target) target = &screen;
    if (frame->layer_end) return end_corner(slot, batch, &batch->drawn_bound, target);
    struct Focal_LayerGLCornerClip corner;
    if (Focal_Effects_resolveCorner(frame, &corner)) return -1;
    return begin_corner(slot, batch, &corner, &batch->drawn_bound, target);
}

static int draw_blur_item(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    struct Focal_LayerGL *batch = frame->batch;
    struct effect_slot *slot = get_slot(batch, Focal_Effects_drawers.blur);
    if (!slot) return -1;
    if (ensure_quad_buffers(slot)) return -1;
    if (!frame->layer_end)
        return begin_blur(slot, frame);
    const struct Focal_GLTarget screen = {.box = {0, 0, frame->width, frame->height}};
    return end_blur(slot, batch, &screen);
}

static void destroy_drawer(void *context, const void *owner)
{
    struct effect_slot *slot = find_slot(owner);
    if (!slot) return;
    const int *id = context;
    slot->drawers &= ~(1u << *id);
    if (id == &Focal_Effects_drawers.mesh) retire_mesh(owner);
    if (slot->drawers) return;
#if FOCAL_FLUID_LIVE_BACKDROP
    release_live(slot);
#endif
    retire_mesh(owner);
    if (slot->quad_vbo || slot->quad_ibo) {
        unsigned int bufs[2] = {slot->quad_vbo, slot->quad_ibo};
        gles_delete_buffers(2, bufs);
    }
    if (slot->opaque_capture.tex) gles_delete_textures(1, &slot->opaque_capture.tex);
    for (int i = 0; i < SCRATCH_COUNT; ++i) {
        if (slot->scratch[i].fbo) gles_delete_framebuffers(1, &slot->scratch[i].fbo);
        if (slot->scratch[i].tex) gles_delete_textures(1, &slot->scratch[i].tex);
    }
    for (int i = 0; i < FOCAL_LAYER_GL_LAYER_DEPTH; ++i) {
        if (slot->blur_stack[i].surface.fbo) gles_delete_framebuffers(1, &slot->blur_stack[i].surface.fbo);
        if (slot->blur_stack[i].surface.tex) gles_delete_textures(1, &slot->blur_stack[i].surface.tex);
        for (int s = 0; s < 2; ++s) {
            if (slot->corner_stack[i].strips[s].capture.storage.tex)
                gles_delete_textures(1, &slot->corner_stack[i].strips[s].capture.storage.tex);
        }
    }
    for (int i = 0; i < MASK_CACHE_COUNT; ++i) {
        if (slot->masks[i].tex) gles_delete_textures(1, &slot->masks[i].tex);
    }
    struct effect_slot **link = &effect_slots;
    while (*link != slot) link = &(*link)->next;
    *link = slot->next;
    if (slot->mask_pixels) slot->release(slot->mask_pixels);
    slot->release(slot);
}

int Focal_Effects_register(void)
{
    const struct Focal_LayerGLCustom drawers[] = {
        {.draw = draw_backdrop_item, .destroy = destroy_drawer, .context = &Focal_Effects_drawers.backdrop},
        {.draw = draw_corner_item, .destroy = destroy_drawer, .context = &Focal_Effects_drawers.corner},
        {.draw = draw_mesh, .destroy = destroy_drawer, .context = &Focal_Effects_drawers.mesh},
        {.draw = draw_blur_item, .destroy = destroy_drawer, .context = &Focal_Effects_drawers.blur},
    };
    return Focal_Effects_registerDrawers(drawers);
}
