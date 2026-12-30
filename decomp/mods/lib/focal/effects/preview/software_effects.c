#include "focal_software_effects.h"
#include "focal_corner_mask.h"
#include "focal_software_drawer.h"
#include "focal_effects_fades.h"
#include "focal_effects_refraction.h"

#include <string.h>

static void *software_allocate(const struct Focal_LayerGL *batch, size_t bytes)
{
    if (!batch || !batch->allocate || !batch->release || bytes > (size_t)~0u) return 0;
    return batch->allocate((unsigned int)bytes);
}

static void *software_allocate_clear(const struct Focal_LayerGL *batch, size_t bytes)
{
    void *memory = software_allocate(batch, bytes);
    if (memory) memset(memory, 0, bytes);
    return memory;
}

static void software_release(const struct Focal_LayerGL *batch, void *memory)
{
    if (memory && batch && batch->release) batch->release(memory);
}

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

static void draw_mesh_triangles(const struct Focal_EffectsMeshGeometry *geometry,
                                const short clip[4], int origin_x, int origin_y,
                                unsigned char *pixels, int width, int height, int coverage)
{
    const int left = Focal_Software_max(0, clip[0] - origin_x);
    const int top = Focal_Software_max(0, clip[1] - origin_y);
    const int right = Focal_Software_min(width, clip[2] - origin_x);
    const int bottom = Focal_Software_min(height, clip[3] - origin_y);
    if (right <= left || bottom <= top) return;

    for (unsigned int idx = 0; idx + 2u < geometry->index_count; idx += 3u) {
        const struct Focal_LayerGLVertex *v0 = &geometry->vertices[geometry->indices[idx + 0u]];
        const struct Focal_LayerGLVertex *v1 = &geometry->vertices[geometry->indices[idx + 1u]];
        const struct Focal_LayerGLVertex *v2 = &geometry->vertices[geometry->indices[idx + 2u]];
        float x0 = (float)v0->x / FOCAL_DL_SUBPIXEL - origin_x;
        float y0 = (float)v0->y / FOCAL_DL_SUBPIXEL - origin_y;
        float x1 = (float)v1->x / FOCAL_DL_SUBPIXEL - origin_x;
        float y1 = (float)v1->y / FOCAL_DL_SUBPIXEL - origin_y;
        float x2 = (float)v2->x / FOCAL_DL_SUBPIXEL - origin_x;
        float y2 = (float)v2->y / FOCAL_DL_SUBPIXEL - origin_y;
        float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
        if (m_fabsf(area) < 1e-6f) continue;
        if (area < 0.0f) {
            const struct Focal_LayerGLVertex *tv = v1; v1 = v2; v2 = tv;
            float tx = x1; x1 = x2; x2 = tx;
            float ty = y1; y1 = y2; y2 = ty;
            area = -area;
        }
        int bx0 = Focal_Software_max(left, m_floor_i(min_f(x0, min_f(x1, x2))));
        int by0 = Focal_Software_max(top, m_floor_i(min_f(y0, min_f(y1, y2))));
        int bx1 = Focal_Software_min(right, m_ceil_i(max_f(x0, max_f(x1, x2))));
        int by1 = Focal_Software_min(bottom, m_ceil_i(max_f(y0, max_f(y1, y2))));
        if (bx1 <= bx0 || by1 <= by0) continue;

        const int tl0 = (y2 < y1) || (y2 == y1 && x2 < x1);
        const int tl1 = (y0 < y2) || (y0 == y2 && x0 < x2);
        const int tl2 = (y1 < y0) || (y1 == y0 && x1 < x0);
        const float inv_area = 1.0f / area;
        for (int y = by0; y < by1; ++y) {
            const float py = (float)y + 0.5f;
            unsigned char *dst = pixels + ((size_t)y * width + bx0) * 4u;
            for (int x = bx0; x < bx1; ++x, dst += 4) {
                const float px = (float)x + 0.5f;
                const float w0 = (x1 - px) * (y2 - py) - (y1 - py) * (x2 - px);
                const float w1 = (x2 - px) * (y0 - py) - (y2 - py) * (x0 - px);
                const float w2 = (x0 - px) * (y1 - py) - (y0 - py) * (x1 - px);
                if (w0 < 0.0f || (w0 == 0.0f && !tl0)) continue;
                if (w1 < 0.0f || (w1 == 0.0f && !tl1)) continue;
                if (w2 < 0.0f || (w2 == 0.0f && !tl2)) continue;
                const float b0 = clamp_f(w0 * inv_area, 0.0f, 1.0f);
                const float b1 = clamp_f(w1 * inv_area, 0.0f, 1.0f);
                const float b2 = clamp_f(1.0f - b0 - b1, 0.0f, 1.0f);
                const unsigned int alpha = (unsigned int)(b0 * v0->rgba[3] + b1 * v1->rgba[3] +
                                                           b2 * v2->rgba[3] + 0.5f);
                const unsigned int inv = 255u - alpha;
                if (!coverage) {
                    for (unsigned int c = 0; c < 3; ++c) {
                        const unsigned int paint = (unsigned int)(b0 * v0->rgba[c] + b1 * v1->rgba[c] +
                                                                   b2 * v2->rgba[c] + 0.5f);
                        dst[c] = Focal_Software_roundedByte(paint * alpha + dst[c] * inv);
                    }
                }
                dst[3] = alpha + Focal_Software_roundedByte(dst[3] * inv);
            }
        }
    }
}

static void sample_bilinear_rgba(const unsigned char *src, int sw, int sh,
                                 float sx, float sy, int clamp_edges, float out[4])
{
    /* Texel centers at i + 0.5 in [0..sw] x [0..sh]. */
    float x = sx - 0.5f, y = sy - 0.5f;
    if (clamp_edges) {
        x = clamp_f(x, 0.0f, (float)(sw - 1));
        y = clamp_f(y, 0.0f, (float)(sh - 1));
    }
    int x0 = m_floor_i(x), y0 = m_floor_i(y);
    float dx = x - (float)x0, dy = y - (float)y0;
    float w00 = (1.0f - dx) * (1.0f - dy);
    float w10 = dx * (1.0f - dy);
    float w01 = (1.0f - dx) * dy;
    float w11 = dx * dy;
    int xs[2] = {x0, x0 + 1};
    int ys[2] = {y0, y0 + 1};
    float ws[4] = {w00, w10, w01, w11};
    for (int c = 0; c < 4; ++c) out[c] = 0.0f;
    for (int j = 0; j < 2; ++j) {
        int py = ys[j];
        if (clamp_edges) py = Focal_Software_max(0, Focal_Software_min(sh - 1, py));
        for (int i = 0; i < 2; ++i) {
            int px = xs[i];
            if (clamp_edges) px = Focal_Software_max(0, Focal_Software_min(sw - 1, px));
            float w = ws[j * 2 + i];
            if (px < 0 || px >= sw || py < 0 || py >= sh) continue;
            const unsigned char *p = src + ((size_t)py * sw + px) * 4u;
            for (int c = 0; c < 4; ++c) out[c] += p[c] * w;
        }
    }
}

static void blur_pass_cpu(const unsigned char *src, int sw, int sh,
                          unsigned char *dst, int dw, int dh,
                          float dx, float dy, int clamp_edges)
{
    static const float sx[4] = {-1.0f, 1.0f, -1.0f, 1.0f};
    static const float sy[4] = {1.0f, 1.0f, -1.0f, -1.0f};
    static const int wt[4] = {64, 64, 64, 63};
    const float scale_x = (float)sw / (float)dw;
    const float scale_y = (float)sh / (float)dh;
    for (int y = 0; y < dh; ++y) {
        const float cy = ((float)y + 0.5f) * scale_y;
        unsigned char *row = dst + (size_t)y * dw * 4u;
        for (int x = 0; x < dw; ++x, row += 4) {
            const float cx = ((float)x + 0.5f) * scale_x;
            int acc[4] = {0, 0, 0, 0};
            for (int t = 0; t < 4; ++t) {
                float s[4];
                sample_bilinear_rgba(src, sw, sh, cx + sx[t] * dx, cy + sy[t] * dy, clamp_edges, s);
                const float wf = (float)wt[t] / 255.0f;
                for (int c = 0; c < 4; ++c) acc[c] += (int)(s[c] * wf + 0.5f);
            }
            for (int c = 0; c < 4; ++c)
                row[c] = (unsigned char)(acc[c] < 0 ? 0 : (acc[c] > 255 ? 255 : acc[c]));
        }
    }
}

/* Ping-pong the same stage plan used by GLES. Each destination needs only
 * its largest level, even for a four-level pyramid. */
static unsigned char *blur_pixels(unsigned char *src, int w, int h, float sigma_x, float sigma_y,
                                  int clamp_edges, unsigned char *scratch)
{
    struct Focal_EffectsBlurPass passes[FOCAL_EFFECTS_BLUR_PASSES];
    const unsigned int count = Focal_Effects_blurPlan(w, h, sigma_x, sigma_y, passes);
    const size_t bytes = (size_t)w * h * 4u;
    for (unsigned int i = 0; i < count; ++i) {
        const struct Focal_EffectsBlurPass *pass = &passes[i];
        unsigned char *dst = scratch + (i % 2) * bytes;
        blur_pass_cpu(src, w, h, dst, pass->width, pass->height, pass->dx, pass->dy, clamp_edges);
        src = dst;
        w = pass->width;
        h = pass->height;
    }
    return src;
}

static int draw_mesh(const struct Focal_LayerGLCustomFrame *frame, int x, int y,
                     unsigned char *pixels, int w, int h, int coverage)
{
    struct Focal_EffectsMeshStorage *mesh = software_allocate(frame->batch, sizeof *mesh);
    if (!mesh) return -1;
    struct Focal_EffectsMeshGeometry geometry = {.vertices = mesh->vertices, .indices = mesh->indices};
    const int result = Focal_Effects_meshGeometry(frame, &geometry);
    if (!result) draw_mesh_triangles(&geometry, frame->scissor, x, y, pixels, w, h, coverage);
    software_release(frame->batch, mesh);
    return result;
}

/* Match submit_backdrop's two triangles in each mesh cell. Only source
 * coordinates bend. Coverage is applied afterward in destination space. */
struct lens_capture {
    const struct Focal_EffectsBackdropFrame *frame;
    const unsigned char *source;
    unsigned char *output;
    int cx, cy, width, height;
    int left, top, right, bottom;
};

static void refract_cell(const struct lens_capture *cap, float l, float t,
                         float r, float b)
{
    if (r <= l || b <= t) return;
    const int left = Focal_Software_max(cap->left, m_ceil_i(l - 0.5f));
    const int right = Focal_Software_min(cap->right, m_ceil_i(r - 0.5f));
    const int top = Focal_Software_max(cap->top, m_ceil_i(t - 0.5f));
    const int bottom = Focal_Software_min(cap->bottom, m_ceil_i(b - 0.5f));
    if (left >= right || top >= bottom) return;
    float offset[4][2];
    for (int k = 0; k < 4; ++k)
        Focal_LayerGL_refractionOffset(cap->frame->box, &cap->frame->corners, cap->frame->refraction, cap->frame->param & 255u,
            k == 1 || k == 2 ? r : l, k >= 2 ? b : t,
            &offset[k][0], &offset[k][1]);
    for (int y = top; y < bottom; ++y) {
        float v = (y + 0.5f - t) / (b - t);
        for (int x = left; x < right; ++x) {
            float u = (x + 0.5f - l) / (r - l);
            const float *side = offset[u >= v ? 1 : 3];
            float wa = 1 - max_f(u, v), ws = m_fabsf(u - v), wc = min_f(u, v);
            float rgba[4];
            sample_bilinear_rgba(cap->source, cap->width, cap->height,
                x + 0.5f - cap->cx + wa * offset[0][0] + ws * side[0] + wc * offset[2][0],
                y + 0.5f - cap->cy + wa * offset[0][1] + ws * side[1] + wc * offset[2][1],
                1, rgba);
            unsigned char *dst = cap->output + 4u * ((size_t)(y - cap->cy) * cap->width + (x - cap->cx));
            for (int k = 0; k < 4; ++k) dst[k] = (unsigned char)(rgba[k] + 0.5f);
        }
    }
}

static void refract_quad(const struct lens_capture *cap, float l, float t, float r, float b)
{
    const short *box = cap->frame->box;
    int n = Focal_LayerGL_refractionDivisions(cap->frame->param & 255u);
    for (int j = 0; j < n; ++j) {
        float top = Focal_LayerGL_gridPoint(box[1], box[3], j, n, cap->frame->param & 255u);
        float bottom = Focal_LayerGL_gridPoint(box[1], box[3], j + 1, n, cap->frame->param & 255u);
        for (int i = 0; i < n; ++i) {
            float left = Focal_LayerGL_gridPoint(box[0], box[2], i, n, cap->frame->param & 255u);
            float right = Focal_LayerGL_gridPoint(box[0], box[2], i + 1, n, cap->frame->param & 255u);
            refract_cell(cap, i ? max_f(l, left) : l, j ? max_f(t, top) : t,
                         i + 1 < n ? min_f(r, right) : r, j + 1 < n ? min_f(b, bottom) : b);
        }
    }
}

static void refract_backdrop(const struct lens_capture *cap, int group)
{
    if (group) {
        refract_quad(cap, cap->left, cap->top, cap->right, cap->bottom);
        return;
    }
    const struct Focal_EffectsBackdropFrame *frame = cap->frame;
    float l = frame->box[0] + frame->edge_offset[0], t = frame->box[1] + frame->edge_offset[1];
    float r = frame->box[2] + frame->edge_offset[2], b = frame->box[3] + frame->edge_offset[3];
    for (int k = 0; k < 4; ++k)
        refract_quad(cap, k & 1 ? (l+r)*0.5f : l-0.5f, k & 2 ? (t+b)*0.5f : t-0.5f,
                     k & 1 ? r+0.5f : (l+r)*0.5f, k & 2 ? b+0.5f : (t+b)*0.5f);
}

/* Composite premultiplied source with coverage in destination space. */
static void composite(unsigned char *dst, const unsigned char *src, float coverage)
{
    const unsigned int a = (unsigned int)(coverage * src[3] + 0.5f);
    const unsigned int inv = 255u - a;
    for (int c = 0; c < 3; ++c)
        dst[c] = clamp_f(src[c] * coverage + dst[c] * (inv / 255.0f) + 0.5f, 0, 255);
    dst[3] = a + Focal_Software_roundedByte(dst[3] * inv);
}

static int group_mask(const struct Focal_LayerGLCustomFrame *frame,
                      const struct Focal_SoftwareDrawContext *context, unsigned char *mask,
                      int x0, int y0, int w, int h)
{
    const struct Focal_LayerGL *batch = frame->batch;
    const unsigned int end = Focal_Effects_backdropEndSpan(batch, frame->span);
    int explicit_mask = 0;
    for (unsigned int s = frame->span + 1; s < end && !explicit_mask; ++s) {
        uint32_t flags;
        explicit_mask = Focal_Effects_meshFrame(batch, s, &flags) &&
                        (flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK);
    }
    memset(mask, 0, (size_t)w * h * 4u);
    for (unsigned int s = frame->span + 1; s < end; ++s) {
        const struct Focal_LayerGLSpan *span = &batch->spans[s];
        uint32_t flags;
        const struct Focal_LayerGLCustomFrame *mesh = Focal_Effects_meshFrame(batch, s, &flags);
        if (mesh) {
            if (explicit_mask == !!(flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK) &&
                draw_mesh(mesh, x0, y0, mask, w, h, 1)) return -1;
            continue;
        }
        if (explicit_mask || span->texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) continue;
        const struct Focal_BatchTexture page = Focal_Batch_texture(batch, context->glyphs,
            context->vectors, context->vector_pixels, span->texture);
        if (!page.pixels) continue;
        const short clip[4] = {span->clip[0] - x0, span->clip[1] - y0,
                               span->clip[2] - x0, span->clip[3] - y0};
        for (unsigned int q = span->first; q < span->first + span->count; ++q) {
            struct Focal_LayerGLVertex quad[4];
            memcpy(quad, batch->vertices + q * 4, sizeof quad);
            for (unsigned int i = 0; i < 4; ++i) {
                quad[i].x -= x0;
                quad[i].y -= y0;
                quad[i].paint = UINT32_MAX;
            }
            Focal_Software_drawQuad(quad, clip, &page, span->texture == 0, mask, w, h);
        }
    }
    return 0;
}

struct backdrop_pixels {
    size_t capacity;
    unsigned char data[];
};

static void releaseBackdropPixels(const struct Focal_LayerGLCustomFrame *frame, void *state)
{
    software_release(frame->batch, state);
}

static int drawBackdropPixels(const struct Focal_LayerGLCustomFrame *custom,
                                     const struct Focal_SoftwareDrawContext *context)
{
    const struct Focal_LayerGL *batch = custom->batch;
    const int width = custom->width, height = custom->height;
    unsigned char *pixels = *context->target;
    struct Focal_EffectsBackdropFrame material;
    if (Focal_Effects_resolveBackdrop(custom, &material)) return -1;
    if (material.kind == FOCAL_EFFECTS_BACKDROP_END || material.opacity <= 0) return 0;
    const struct Focal_EffectsBackdropFrame *frame = &material;
    const int is_group = frame->kind == FOCAL_EFFECTS_BACKDROP_GROUP;
    const int dx0 = Focal_Software_max(0, Focal_Software_max(frame->box[0], frame->scissor[0]));
    const int dy0 = Focal_Software_max(0, Focal_Software_max(frame->box[1], frame->scissor[1]));
    const int dx1 = Focal_Software_min(width, Focal_Software_min(frame->box[2], frame->scissor[2]));
    const int dy1 = Focal_Software_min(height, Focal_Software_min(frame->box[3], frame->scissor[3]));
    if (dx1 <= dx0 || dy1 <= dy0) return 0;

    const float sigma = (float)((frame->param >> 8) & 255u) * 0.25f;
    const float saturation = (float)((frame->param >> 16) & 255u) / 16.0f;
    if (!frame->refraction && !sigma && saturation == 1) return 0;
    const int pad = frame->refraction + (sigma > 0.0f ? m_ceil_i(sigma * 2.5f) + 2 : 0);
    const int wx0 = Focal_Software_max(0, dx0 - pad), wy0 = Focal_Software_max(0, dy0 - pad);
    const int wx1 = Focal_Software_min(width, dx1 + pad), wy1 = Focal_Software_min(height, dy1 + pad);
    if (wx1 <= wx0 || wy1 <= wy0) return 0;
    const int cx0 = wx0 & ~7;
    const int cy1 = height - ((height - wy1) & ~7);
    const int cw = Focal_Software_min(width - cx0, (wx1 - cx0 + 7) & ~7);
    const int ch = Focal_Software_min(cy1, (cy1 - wy0 + 7) & ~7);
    const int cy0 = cy1 - ch;
    if (cw <= 0 || ch <= 0) return 0;

    const size_t bytes = (size_t)cw * ch * 4u;
    const size_t surfaces = sigma > 0.1f ? 3 : 1 + (frame->refraction != 0);
    const int dw = dx1 - dx0, dh = dy1 - dy0;
    const size_t mask_bytes = is_group ? (size_t)dw * dh * 4u : 0;
    if (mask_bytes > UINT32_MAX - sizeof(struct backdrop_pixels) ||
        bytes > (UINT32_MAX - sizeof(struct backdrop_pixels) - mask_bytes) / surfaces) return -1;
    const size_t required = bytes * surfaces + mask_bytes;
    struct backdrop_pixels *scratch = *context->state;
    if (!scratch || scratch->capacity < required) {
        struct backdrop_pixels *replacement = software_allocate(batch, sizeof *scratch + required);
        if (!replacement) return -1;
        software_release(batch, scratch);
        *context->state = scratch = replacement;
        scratch->capacity = required;
    }
    unsigned char *cap = scratch->data;
    for (int y = 0; y < ch; ++y)
        memcpy(cap + (size_t)y * cw * 4u, pixels + ((size_t)(cy0 + y) * width + cx0) * 4u, (size_t)cw * 4u);
    unsigned char *blurred = blur_pixels(cap, cw, ch, sigma, sigma, 1, cap + bytes);

    if (m_fabsf(saturation - 1.0f) >= 0.01f) {
        for (int i = 0; i < cw * ch; ++i) {
            unsigned char *p = blurred + (size_t)i * 4u;
            float r = p[0], g = p[1], b = p[2];
            float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            p[0] = (unsigned char)clamp_f(y + (r - y) * saturation + 0.5f, 0.0f, 255.0f);
            p[1] = (unsigned char)clamp_f(y + (g - y) * saturation + 0.5f, 0.0f, 255.0f);
            p[2] = (unsigned char)clamp_f(y + (b - y) * saturation + 0.5f, 0.0f, 255.0f);
        }
    }

    if (frame->refraction) {
        unsigned char *refracted = blurred == cap ? cap + bytes : cap;
        refract_backdrop(&(struct lens_capture){
            frame, blurred, refracted, cx0, cy0, cw, ch, dx0, dy0, dx1, dy1
        }, is_group);
        blurred = refracted;
    }

    unsigned char *mask = is_group ? cap + bytes * surfaces : 0;
    if (mask && group_mask(custom, context, mask, dx0, dy0, dw, dh)) return -1;
    const float opacity = clamp_f(frame->opacity, 0, 1);
    const struct Focal_EffectsFadeProfile *fade = Focal_Effects_fadeProfile(custom);
    const float l = frame->box[0] + frame->edge_offset[0], t = frame->box[1] + frame->edge_offset[1];
    const float r = frame->box[2] + frame->edge_offset[2], b = frame->box[3] + frame->edge_offset[3];
    for (int y = dy0; y < dy1; ++y) {
        unsigned char *dst = pixels + ((size_t)y * width + dx0) * 4u;
        const unsigned char *src = blurred + ((size_t)(y - cy0) * cw + (dx0 - cx0)) * 4u;
        for (int x = dx0; x < dx1; ++x, dst += 4, src += 4) {
            const float fx = x + 0.5f, fy = y + 0.5f;
            const int right = fx >= (l + r) * 0.5f, bottom = fy >= (t + b) * 0.5f;
            const int c = right + 2 * bottom;
            const float coverage = mask ? mask[4u * ((size_t)(y - dy0) * dw + (x - dx0)) + 3] / 255.0f :
                Focal_CornerMask_ellipseCoverage(right ? r - fx : fx - l, bottom ? b - fy : fy - t,
                                         frame->corners.x[c], frame->corners.y[c]);
            composite(dst, src, opacity * coverage * Focal_Effects_fadeOpacity(fade, fx, fy));
        }
    }
    return 0;
}

static int drawMeshPixels(const struct Focal_LayerGLCustomFrame *frame,
                                  const struct Focal_SoftwareDrawContext *context)
{
    uint32_t flags;
    if (!Focal_Effects_meshFrame(frame->batch, frame->span, &flags)) return -1;
    if (flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK) return 0;
    return draw_mesh(frame, 0, 0, *context->target, frame->width, frame->height, 0);
}

struct corner_snapshot {
    unsigned char *saved;
    size_t capacity;
    struct Focal_LayerGLCornerClip clip;
    struct Focal_BackdropCorners radii;
    struct FM_Rect bounds[4];
};
struct corner_stack {
    unsigned int depth;
    struct corner_snapshot frames[FOCAL_LAYER_GL_LAYER_DEPTH];
};

static size_t corner_bytes(const struct FM_Rect *box)
{
    if (box->right <= box->left || box->bottom <= box->top) return 0;
    return (size_t)(box->right - box->left) * (box->bottom - box->top) * 4u;
}

static int save_corners(const struct Focal_LayerGLCustomFrame *frame,
                        struct corner_snapshot *entry, const unsigned char *pixels)
{
    if (Focal_Effects_resolveCorner(frame, &entry->clip)) return -1;
    const struct Focal_LayerGLCornerClip *clip = &entry->clip;
    Focal_Effects_cornerRadii(clip, &entry->radii);
    size_t bytes = 0;
    for (int i = 0; i < 4; ++i) {
        const int x = clip->box[i & 1 ? 2 : 0], y = clip->box[i & 2 ? 3 : 1];
        const float rx = entry->radii.x[i], ry = entry->radii.y[i];
        const struct FM_Rect bounds = {
            Focal_Software_max(Focal_Software_max(0, clip->clip[0]), i & 1 ? m_floor_i(x - rx) : x),
            Focal_Software_max(Focal_Software_max(0, clip->clip[1]), i & 2 ? m_floor_i(y - ry) : y),
            Focal_Software_min(Focal_Software_min(frame->width, clip->clip[2]), i & 1 ? x : m_ceil_i(x + rx)),
            Focal_Software_min(Focal_Software_min(frame->height, clip->clip[3]), i & 2 ? y : m_ceil_i(y + ry)),
        };
        entry->bounds[i] = bounds;
        const size_t size = corner_bytes(&bounds);
        if (size > UINT32_MAX - bytes) return -1;
        bytes += size;
    }
    if (bytes > entry->capacity) {
        unsigned char *replacement = software_allocate(frame->batch, bytes);
        if (!replacement) return -1;
        software_release(frame->batch, entry->saved);
        entry->saved = replacement;
        entry->capacity = bytes;
    }
    if (!bytes) return 0;
    unsigned char *dst = entry->saved;
    for (int i = 0; i < 4; ++i) {
        const struct FM_Rect *box = &entry->bounds[i];
        if (!corner_bytes(box)) continue;
        const size_t stride = (size_t)(box->right - box->left) * 4u;
        for (int y = box->top; y < box->bottom; ++y, dst += stride)
            memcpy(dst, pixels + ((size_t)y * frame->width + box->left) * 4u, stride);
    }
    return 0;
}

static int drawCornerPixels(const struct Focal_LayerGLCustomFrame *frame,
                                    const struct Focal_SoftwareDrawContext *context)
{
    unsigned char *pixels = *context->target;
    struct corner_stack *stack = *context->state;
    if (!frame->layer_end) {
        if (!stack) {
            stack = software_allocate_clear(frame->batch, sizeof *stack);
            if (!stack) return -1;
            *context->state = stack;
        }
        if (stack->depth == FOCAL_LAYER_GL_LAYER_DEPTH) return -1;
        if (save_corners(frame, &stack->frames[stack->depth], pixels)) return -1;
        ++stack->depth;
        return 0;
    }
    if (!stack || !stack->depth) return -1;
    const struct corner_snapshot *entry = &stack->frames[--stack->depth];
    const struct Focal_LayerGLCornerClip *clip = &entry->clip;
    const float power = Focal_CornerMask_power(clip->exponent);
    const int concave = clip->exponent < 0;
    const unsigned char *saved = entry->saved;
    for (int i = 0; i < 4; ++i) {
        const struct FM_Rect *box = &entry->bounds[i];
        if (!corner_bytes(box)) continue;
        const float rx = entry->radii.x[i], ry = entry->radii.y[i];
        for (int y = box->top; y < box->bottom; ++y) {
            const float dy = i & 2 ? clip->box[3] - (y + 0.5f) : y + 0.5f - clip->box[1];
            if (dy < 0 || dy >= ry) {
                saved += (size_t)(box->right - box->left) * 4u;
                continue;
            }
            const struct Focal_CornerAxis row = Focal_CornerMask_axis(dy, ry, power, concave);
            unsigned char *dst = pixels + ((size_t)y * frame->width + box->left) * 4u;
            for (int x = box->left; x < box->right; ++x, dst += 4, saved += 4) {
                const float dx = i & 1 ? clip->box[2] - (x + 0.5f) : x + 0.5f - clip->box[0];
                if (dx < 0 || dx >= rx) continue;
                const struct Focal_CornerAxis column = Focal_CornerMask_axis(dx, rx, power, concave);
                const float restore = Focal_CornerMask_restore(column, row, concave);
                for (int c = 0; c < 4; ++c)
                    dst[c] = saved[c] * restore + dst[c] * (1 - restore) + 0.5f;
            }
        }
    }
    return 0;
}

static void releaseCornerPixels(const struct Focal_LayerGLCustomFrame *frame, void *state)
{
    struct corner_stack *stack = state;
    for (unsigned int i = 0; i < FOCAL_LAYER_GL_LAYER_DEPTH; ++i)
        software_release(frame->batch, stack->frames[i].saved);
    software_release(frame->batch, stack);
}

struct blur_snapshot {
    unsigned char *parent, *pixels;
    struct Focal_EffectsBlur blur;
    int x, y, width, height;
};
struct blur_stack {
    unsigned int depth;
    struct blur_snapshot frames[FOCAL_LAYER_GL_LAYER_DEPTH];
    unsigned char *scratch;
    size_t capacity;
};

static int drawBlurPixels(const struct Focal_LayerGLCustomFrame *frame,
                                  const struct Focal_SoftwareDrawContext *context)
{
    const struct Focal_LayerGL *batch = frame->batch;
    const int width = frame->width, height = frame->height;
    struct blur_stack *stack = *context->state;
    if (!frame->layer_end) {
        if (!stack) {
            stack = software_allocate_clear(batch, sizeof *stack);
            if (!stack) return -1;
            *context->state = stack;
        }
        if (stack->depth == FOCAL_LAYER_GL_LAYER_DEPTH) return -1;
        struct blur_snapshot *entry = &stack->frames[stack->depth];
        if (!frame->payload || frame->payload_size != sizeof entry->blur) return -1;
        memcpy(&entry->blur, frame->payload, sizeof entry->blur);
        const struct Focal_EffectsBlur *blur = &entry->blur;
        const struct FM_Rect content = Focal_Effects_contentBounds(frame);
        const float sigma = max_f(blur->sigma_x, blur->sigma_y);
        const int pad = sigma > 0 ? m_ceil_i(sigma * 2.5f) + 2 : 0;
        const int x0 = Focal_Software_max(0, Focal_Software_max(blur->clip[0], content.left - pad));
        const int y0 = Focal_Software_max(0, Focal_Software_max(blur->clip[1], content.top - pad));
        const int x1 = Focal_Software_min(width, Focal_Software_min(blur->clip[2], content.right + pad));
        const int y1 = Focal_Software_min(height, Focal_Software_min(blur->clip[3], content.bottom + pad));
        entry->x = x0;
        entry->y = y0;
        entry->width = x1 > x0 ? (x1 - x0 + 7) & ~7 : 0;
        entry->height = y1 > y0 ? (y1 - y0 + 7) & ~7 : 0;
        if (!entry->pixels) entry->pixels = software_allocate(batch, context->length);
        if (!entry->pixels) return -1;
        memset(entry->pixels, 0, context->length);
        entry->parent = *context->target;
        *context->target = entry->pixels;
        ++stack->depth;
        return 0;
    }
    if (!stack || !stack->depth) return -1;
    const struct blur_snapshot *entry = &stack->frames[--stack->depth];
    *context->target = entry->parent;
    const int w = entry->width, h = entry->height;
    if (!w || !h || entry->blur.opacity <= 0) return 0;

    const size_t bytes = (size_t)w * h * 4u;
    if (bytes > UINT32_MAX / 3u) return -1;
    if (stack->capacity < 3 * bytes) {
        unsigned char *replacement = software_allocate(batch, 3 * bytes);
        if (!replacement) return -1;
        software_release(batch, stack->scratch);
        stack->scratch = replacement;
        stack->capacity = 3 * bytes;
    }
    unsigned char *crop = stack->scratch;
    const int copy_w = Focal_Software_min(w, width - entry->x);
    const int copy_h = Focal_Software_min(h, height - entry->y);
    memset(crop, 0, bytes);
    for (int y = 0; y < copy_h; ++y)
        memcpy(crop + (size_t)y * w * 4u,
               entry->pixels + ((size_t)(entry->y + y) * width + entry->x) * 4u, (size_t)copy_w * 4u);
    const unsigned char *filtered = blur_pixels(crop, w, h, entry->blur.sigma_x, entry->blur.sigma_y,
                                                  0, crop + bytes);
    const int right = Focal_Software_min(entry->blur.clip[2], entry->x + copy_w);
    const int bottom = Focal_Software_min(entry->blur.clip[3], entry->y + copy_h);
    const float opacity = clamp_f(entry->blur.opacity, 0, 1);
    for (int y = entry->y; y < bottom; ++y) {
        unsigned char *dst = entry->parent + ((size_t)y * width + entry->x) * 4u;
        const unsigned char *src = filtered + (size_t)(y - entry->y) * w * 4u;
        for (int x = entry->x; x < right; ++x, dst += 4, src += 4) composite(dst, src, opacity);
    }
    return 0;
}

static void releaseBlurPixels(const struct Focal_LayerGLCustomFrame *frame, void *state)
{
    const struct Focal_LayerGL *batch = frame->batch;
    struct blur_stack *stack = state;
    for (unsigned int i = 0; i < FOCAL_LAYER_GL_LAYER_DEPTH; ++i)
        software_release(batch, stack->frames[i].pixels);
    software_release(batch, stack->scratch);
    software_release(batch, stack);
}

int Focal_Software_registerEffects(void)
{
    const struct Focal_LayerGLCustom drawers[4] = {0};
    if (Focal_Effects_registerDrawers(drawers)) return -1;
    const struct Focal_EffectsDrawerIDs *ids = &Focal_Effects_drawers;
    if (Focal_Software_setDrawer(ids->backdrop,
            &(struct Focal_SoftwareDrawer){drawBackdropPixels, releaseBackdropPixels}) ||
        Focal_Software_setDrawer(ids->corner,
            &(struct Focal_SoftwareDrawer){drawCornerPixels, releaseCornerPixels}) ||
        Focal_Software_setDrawer(ids->mesh,
            &(struct Focal_SoftwareDrawer){.draw = drawMeshPixels}) ||
        Focal_Software_setDrawer(ids->blur,
            &(struct Focal_SoftwareDrawer){drawBlurPixels, releaseBlurPixels})) return -1;
    return 0;
}
