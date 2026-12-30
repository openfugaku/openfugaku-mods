#include "focal_effects_payloads.h"
#include "focal_layer_gl.h"
#include "focal_effects_fades.h"
#include "focal_effects_filters.h"
#include "focal_display_list.h"
#include <string.h>

struct Focal_EffectsDrawerIDs Focal_Effects_drawers;
uint8_t Focal_Effects_edgeFilter;

int Focal_Effects_registerDrawers(const struct Focal_LayerGLCustom drawers[4])
{
    int *ids[] = {&Focal_Effects_drawers.backdrop, &Focal_Effects_drawers.corner,
                  &Focal_Effects_drawers.mesh, &Focal_Effects_drawers.blur};
    for (unsigned int i = 0; i < sizeof ids / sizeof ids[0]; ++i) {
        if (*ids[i]) continue;
        const int id = Focal_LayerGL_registerEnabledCustom(&drawers[i]);
        if (id < 1) return -1;
        *ids[i] = id;
    }
    return Focal_Effects_registerFilters();
}

const struct Focal_EffectsFadeProfile *Focal_Effects_fadeProfile(
    const struct Focal_LayerGLCustomFrame *frame)
{
    return frame->split_filter && frame->split_filter == Focal_LayerGL_filter(Focal_Effects_edgeFilter) ?
        frame->split_state : 0;
}

static float minimum(float a, float b) { return a < b ? a : b; }
static float maximum(float a, float b) { return a > b ? a : b; }

static int rounded(float value)
{
    return (int)(value + (value < 0.0f ? -0.5f : 0.5f));
}

static short subpixel(float pixels)
{
    return (short)rounded(maximum(-32768.0f, minimum(32767.0f, pixels * FOCAL_DL_SUBPIXEL)));
}

int Focal_Effects_resolveBackdrop(const struct Focal_LayerGLCustomFrame *frame,
                                  struct Focal_EffectsBackdropFrame *backdrop)
{
    struct Focal_EffectsBackdrop material;
    if (frame->payload_size != sizeof material || !frame->payload) return -1;
    memcpy(&material, frame->payload, sizeof material);
    if (material.kind > FOCAL_EFFECTS_BACKDROP_END) return -1;
    *backdrop = (struct Focal_EffectsBackdropFrame){
        .opacity = frame->opacity, .param = material.param,
        .refraction = material.refraction, .kind = material.kind,
    };
    memcpy(backdrop->scissor, frame->scissor, sizeof backdrop->scissor);
    memcpy(backdrop->box, frame->box, sizeof backdrop->box);
    if (material.kind != FOCAL_EFFECTS_BACKDROP_PANE) return 0;

    const float sx = frame->scale_x, sy = frame->scale_y;
    const int flip = (sx < 0.0f) | ((sy < 0.0f) << 1);
    const float right = frame->x + sx * frame->local_width;
    const float bottom = frame->y + sy * frame->local_height;
    const float edges[4] = {minimum(frame->x, right), minimum(frame->y, bottom),
                            maximum(frame->x, right), maximum(frame->y, bottom)};
    const float limit = minimum(frame->local_width, frame->local_height) * 0.5f;
    for (int i = 0; i < 4; ++i) {
        int outer = (int)edges[i];
        if (i < 2 && outer > edges[i]) --outer;
        if (i >= 2 && outer < edges[i]) ++outer;
        backdrop->box[i] = (short)outer;
        backdrop->edge_offset[i] = edges[i] - outer;
        const float radius = minimum(material.radii[i], limit);
        backdrop->corners.x[i ^ flip] = radius * __builtin_fabsf(sx);
        backdrop->corners.y[i ^ flip] = radius * __builtin_fabsf(sy);
    }
    return 0;
}

int Focal_Effects_resolveCorner(const struct Focal_LayerGLCustomFrame *frame,
                                struct Focal_LayerGLCornerClip *corner)
{
    struct Focal_EffectsCorner payload;
    if (frame->payload_size != sizeof payload || !frame->payload) return -1;
    memcpy(&payload, frame->payload, sizeof payload);
    const int flip = (frame->scale_x < 0.0f) | ((frame->scale_y < 0.0f) << 1);
    *corner = (struct Focal_LayerGLCornerClip){
        .scale_x = __builtin_fabsf(frame->scale_x), .scale_y = __builtin_fabsf(frame->scale_y),
        .exponent = payload.exponent,
    };
    memcpy(corner->box, frame->box, sizeof corner->box);
    memcpy(corner->clip, frame->scissor, sizeof corner->clip);
    for (int i = 0; i < 4; ++i) corner->radii[i ^ flip] = subpixel(payload.radii[i]);
    return 0;
}

unsigned int Focal_Effects_layerEndSpan(const struct Focal_LayerGL *batch, unsigned int start)
{
    const uint32_t id = batch->custom[batch->spans[start].first].id;
    unsigned int depth = 1;
    for (unsigned int i = start + 1; i < batch->span_count; ++i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[i];
        if (span->texture != FOCAL_LAYER_GL_CUSTOM_TEXTURE) continue;
        const struct Focal_LayerGLCommand *command = &batch->custom[span->first];
        if (command->id != id) continue;
        if (!command->frame.layer_end) ++depth;
        else if (--depth == 0) return i;
    }
    return batch->span_count;
}

unsigned int Focal_Effects_backdropEndSpan(const struct Focal_LayerGL *batch, unsigned int start)
{
    unsigned int depth = 1;
    for (unsigned int s = start + 1; s < batch->span_count; ++s) {
        const struct Focal_LayerGLSpan *span = &batch->spans[s];
        if (span->texture != FOCAL_LAYER_GL_CUSTOM_TEXTURE ||
            batch->custom[span->first].id != (uint32_t)Focal_Effects_drawers.backdrop) continue;
        const struct Focal_LayerGLCustomFrame *frame = &batch->custom[span->first].frame;
        struct Focal_EffectsBackdrop material;
        if (frame->payload_size != sizeof material || !frame->payload) continue;
        memcpy(&material, frame->payload, sizeof material);
        if (material.kind == FOCAL_EFFECTS_BACKDROP_GROUP) ++depth;
        if (material.kind == FOCAL_EFFECTS_BACKDROP_END && --depth == 0) return s;
    }
    return batch->span_count;
}

static int mesh_header(const struct Focal_LayerGLCustomFrame *frame, struct Focal_EffectsMesh *mesh)
{
    if (frame->payload_size < sizeof *mesh || !frame->payload) return 0;
    memcpy(mesh, frame->payload, sizeof *mesh);
    return mesh->vertex_count && mesh->vertex_count <= FOCAL_EFFECTS_MESH_VERTICES &&
        mesh->index_count && mesh->index_count <= FOCAL_EFFECTS_MESH_INDICES && !(mesh->index_count % 3u) &&
        frame->payload_size == sizeof *mesh + mesh->vertex_count * sizeof(struct Focal_EffectsPackedMeshVertex) +
        mesh->index_count * sizeof(uint16_t);
}

const struct Focal_LayerGLCustomFrame *Focal_Effects_meshFrame(
    const struct Focal_LayerGL *batch, unsigned int span_index, uint32_t *flags)
{
    const struct Focal_LayerGLSpan *span = &batch->spans[span_index];
    if (!Focal_Effects_drawers.mesh || span->texture != FOCAL_LAYER_GL_CUSTOM_TEXTURE ||
        batch->custom[span->first].id != (uint32_t)Focal_Effects_drawers.mesh) return 0;
    const struct Focal_LayerGLCustomFrame *frame = &batch->custom[span->first].frame;
    struct Focal_EffectsMesh mesh;
    if (!mesh_header(frame, &mesh)) return 0;
    *flags = mesh.flags;
    return frame;
}

struct fade_mesh_vertex {
    float x, y;
    float rgba[4];
};

struct fade_mesh_tri {
    struct fade_mesh_vertex v[3];
};

static struct fade_mesh_vertex lerp_fade_vertex(const struct fade_mesh_vertex *a,
                                              const struct fade_mesh_vertex *b, float t)
{
    struct fade_mesh_vertex out;
    out.x = a->x + t * (b->x - a->x);
    out.y = a->y + t * (b->y - a->y);
    for (int i = 0; i < 4; ++i)
        out.rgba[i] = a->rgba[i] + t * (b->rgba[i] - a->rgba[i]);
    return out;
}

static void split_tri_at_axis(struct fade_mesh_tri *tris, unsigned int *tri_count,
                              unsigned int max_tris, unsigned int axis, float cut)
{
    const unsigned int initial = *tri_count;
    for (unsigned int t = 0; t < initial; ++t) {
        const struct fade_mesh_tri tri = tris[t];
        float c[3];
        int side[3];
        int neg = 0, pos = 0;
        for (int k = 0; k < 3; ++k) {
            c[k] = axis ? tri.v[k].y : tri.v[k].x;
            side[k] = c[k] > cut ? 1 : 0;
            if (side[k]) ++pos;
            else ++neg;
        }
        if (!neg || !pos) continue;
        float min_c = c[0] < c[1] ? (c[0] < c[2] ? c[0] : c[2]) : (c[1] < c[2] ? c[1] : c[2]);
        float max_c = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]);
        if (min_c >= cut - 1e-4f || max_c <= cut + 1e-4f) continue;
        if (*tri_count + 2u > max_tris) continue;
        int solo = 0;
        for (int k = 0; k < 3; ++k) {
            int want = (pos == 1) ? 1 : 0;
            if (side[k] == want) { solo = k; break; }
        }
        int k1 = (solo + 1) % 3, k2 = (solo + 2) % 3;
        float t1 = (cut - c[solo]) / (c[k1] - c[solo]);
        float t2 = (cut - c[solo]) / (c[k2] - c[solo]);
        struct fade_mesh_vertex i1 = lerp_fade_vertex(&tri.v[solo], &tri.v[k1], t1);
        struct fade_mesh_vertex i2 = lerp_fade_vertex(&tri.v[solo], &tri.v[k2], t2);
        tris[t] = (struct fade_mesh_tri){{tri.v[solo], i1, i2}};
        tris[(*tri_count)++] = (struct fade_mesh_tri){{i1, tri.v[k1], tri.v[k2]}};
        tris[(*tri_count)++] = (struct fade_mesh_tri){{i1, tri.v[k2], i2}};
    }
}

static struct fade_mesh_vertex mesh_vertex(const struct Focal_LayerGLCustomFrame *frame,
                                          const unsigned char *source, unsigned int index, int mask)
{
    struct Focal_EffectsPackedMeshVertex local;
    memcpy(&local, source + index * sizeof local, sizeof local);
    return (struct fade_mesh_vertex){
        frame->x + frame->scale_x * (local.x / (float)FOCAL_DL_SUBPIXEL),
        frame->y + frame->scale_y * (local.y / (float)FOCAL_DL_SUBPIXEL),
        {local.r, local.g, local.b, local.a * (mask ? 1.0f : frame->opacity)},
    };
}

static uint16_t mesh_index(const unsigned char *source, unsigned int index)
{
    uint16_t value;
    memcpy(&value, source + index * sizeof value, sizeof value);
    return value;
}

static struct Focal_LayerGLVertex paint_vertex(const struct Focal_EffectsFadeProfile *profile,
                                               const struct fade_mesh_vertex *vertex)
{
    const float opacity = Focal_Effects_fadeOpacity(profile, vertex->x, vertex->y);
    return (struct Focal_LayerGLVertex){
        .x = subpixel(vertex->x), .y = subpixel(vertex->y),
        .rgba = {rounded(vertex->rgba[0]), rounded(vertex->rgba[1]), rounded(vertex->rgba[2]),
                 rounded(maximum(0, minimum(255, vertex->rgba[3] * opacity)))},
    };
}

static void split_mesh_triangle(const struct Focal_EffectsFadeProfile *profile,
                                struct fade_mesh_tri *triangles, unsigned int *count)
{
    for (unsigned int f = 0; f < profile->count; ++f) {
        const struct Focal_EffectsFadeRamp *fade = &profile->fades[f];
        for (unsigned int step = 0; step <= 4; ++step) {
            if (fade->start > 0)
                split_tri_at_axis(triangles, count, 64, fade->axis,
                    fade->first + step * fade->start * 0.25f);
            if (fade->end > 0)
                split_tri_at_axis(triangles, count, 64, fade->axis,
                    fade->last - step * fade->end * 0.25f);
        }
    }
}

static struct FM_Rect mesh_bounds(const struct Focal_LayerGLCustomFrame *frame,
                                          const struct Focal_EffectsMesh *mesh)
{
    const unsigned char *source = (const unsigned char *)frame->payload + sizeof *mesh;
    struct Focal_EffectsPackedMeshVertex v;
    memcpy(&v, source, sizeof v);
    int x0 = v.x, x1 = x0, y0 = v.y, y1 = y0;
    for (unsigned int i = 1; i < mesh->vertex_count; ++i) {
        memcpy(&v, source + i * sizeof v, sizeof v);
        const int x = v.x, y = v.y;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    const float sx = frame->scale_x / FOCAL_DL_SUBPIXEL, sy = frame->scale_y / FOCAL_DL_SUBPIXEL;
    const float l = frame->x + sx * (sx < 0 ? x1 : x0), t = frame->y + sy * (sy < 0 ? y1 : y0);
    const float r = frame->x + sx * (sx < 0 ? x0 : x1), b = frame->y + sy * (sy < 0 ? y0 : y1);
    return (struct FM_Rect){(int)l - (l < (int)l), (int)t - (t < (int)t),
                                   (int)r + (r > (int)r), (int)b + (b > (int)b)};
}

int Focal_Effects_meshGeometry(const struct Focal_LayerGLCustomFrame *frame,
                              struct Focal_EffectsMeshGeometry *geometry)
{
    geometry->vertex_count = geometry->index_count = 0;
    struct Focal_EffectsMesh mesh;
    if (!mesh_header(frame, &mesh)) return -1;
    const struct FM_Rect bounds = mesh_bounds(frame, &mesh);
    const short *clip = frame->scissor;
    if (bounds.right <= clip[0] || bounds.bottom <= clip[1] ||
        bounds.left >= clip[2] || bounds.top >= clip[3]) return 0;

    const unsigned char *vertices = (const unsigned char *)frame->payload + sizeof mesh;
    const unsigned char *indices = vertices + mesh.vertex_count * sizeof(struct Focal_EffectsPackedMeshVertex);
    for (unsigned int i = 0; i < mesh.index_count; ++i)
        if (mesh_index(indices, i) >= mesh.vertex_count) return -1;

    const int mask = (mesh.flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK) != 0;
    const struct Focal_EffectsFadeProfile *profile = mask ? 0 : Focal_Effects_fadeProfile(frame);
    if (!Focal_Effects_fadeIntersects(profile, bounds.left, bounds.top, bounds.right, bounds.bottom)) {
        for (unsigned int i = 0; i < mesh.vertex_count; ++i) {
            const struct fade_mesh_vertex vertex = mesh_vertex(frame, vertices, i, mask);
            geometry->vertices[i] = paint_vertex(0, &vertex);
        }
        memcpy(geometry->indices, indices, mesh.index_count * sizeof *geometry->indices);
        geometry->vertex_count = mesh.vertex_count;
        geometry->index_count = mesh.index_count;
        return 0;
    }

    for (unsigned int i = 0; i < mesh.index_count; i += 3) {
        struct fade_mesh_tri triangles[64];
        unsigned int count = 1;
        for (unsigned int k = 0; k < 3; ++k)
            triangles[0].v[k] = mesh_vertex(frame, vertices, mesh_index(indices, i + k), 0);
        split_mesh_triangle(profile, triangles, &count);
        for (unsigned int j = 0; j < count; ++j) {
            const struct Focal_LayerGLVertex paint[] = {
                paint_vertex(profile, &triangles[j].v[0]),
                paint_vertex(profile, &triangles[j].v[1]),
                paint_vertex(profile, &triangles[j].v[2]),
            };
            if (!(paint[0].rgba[3] | paint[1].rgba[3] | paint[2].rgba[3])) continue;
            const unsigned int n = geometry->vertex_count;
            if (n + 3 > FOCAL_EFFECTS_MESH_VERTICES || n + 3 > FOCAL_EFFECTS_MESH_INDICES) return -1;
            memcpy(geometry->vertices + n, paint, sizeof paint);
            for (unsigned int k = 0; k < 3; ++k) geometry->indices[n + k] = n + k;
            geometry->vertex_count = geometry->index_count = n + 3;
        }
    }
    return 0;
}

static void include_bounds(struct FM_Rect *bounds, struct FM_Rect part,
                           const short clip[4])
{
    if (part.left < clip[0]) part.left = clip[0];
    if (part.top < clip[1]) part.top = clip[1];
    if (part.right > clip[2]) part.right = clip[2];
    if (part.bottom > clip[3]) part.bottom = clip[3];
    if (part.left >= part.right || part.top >= part.bottom) return;
    if (part.left < bounds->left) bounds->left = part.left;
    if (part.top < bounds->top) bounds->top = part.top;
    if (part.right > bounds->right) bounds->right = part.right;
    if (part.bottom > bounds->bottom) bounds->bottom = part.bottom;
}

struct FM_Rect Focal_Effects_contentBounds(const struct Focal_LayerGLCustomFrame *frame)
{
    const struct Focal_LayerGL *batch = frame->batch;
    const unsigned int end = Focal_Effects_layerEndSpan(batch, frame->span);
    struct FM_Rect bounds = {32767, 32767, -32768, -32768};
    for (unsigned int i = frame->span + 1; i < end; ++i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[i];
        if (span->texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) {
            const struct Focal_LayerGLCommand *cmd = &batch->custom[span->first];
            const struct Focal_LayerGLCustomFrame *item = &cmd->frame;
            if (cmd->id == (uint32_t)Focal_Effects_drawers.corner ||
                cmd->id == (uint32_t)Focal_Effects_drawers.blur || item->layer_end) continue;
            struct FM_Rect box = {item->box[0], item->box[1], item->box[2], item->box[3]};
            if (cmd->id == (uint32_t)Focal_Effects_drawers.mesh) {
                struct Focal_EffectsMesh mesh;
                if (!mesh_header(item, &mesh) || (mesh.flags & FOCAL_EFFECTS_MESH_BACKDROP_MASK)) continue;
                box = mesh_bounds(item, &mesh);
            } else if (cmd->id == (uint32_t)Focal_Effects_drawers.backdrop) {
                struct Focal_EffectsBackdrop material;
                if (item->payload_size != sizeof material || !item->payload) continue;
                memcpy(&material, item->payload, sizeof material);
                if (material.kind == FOCAL_EFFECTS_BACKDROP_END) continue;
            }
            include_bounds(&bounds, box, span->clip);
            continue;
        }
        for (unsigned int q = span->first; q < span->first + span->count; ++q) {
            const struct Focal_LayerGLVertex *a = &batch->vertices[q * 4], *b = a + 2;
            include_bounds(&bounds, (struct FM_Rect){
                a->x < b->x ? a->x : b->x, a->y < b->y ? a->y : b->y,
                a->x > b->x ? a->x : b->x, a->y > b->y ? a->y : b->y,
            }, span->clip);
        }
    }
    return bounds;
}

void Focal_Effects_cornerRadii(const struct Focal_LayerGLCornerClip *clip,
                               struct Focal_BackdropCorners *corners)
{
    const float sx = clip->scale_x / FOCAL_DL_SUBPIXEL, sy = clip->scale_y / FOCAL_DL_SUBPIXEL;
    for (unsigned int i = 0; i < 4; ++i) {
        const float r = maximum(0, clip->radii[i]);
        corners->x[i] = r * sx;
        corners->y[i] = r * sy;
    }
    /* Keep proportions when adjacent radii meet along an edge. */
    const float w = clip->box[2] - clip->box[0], h = clip->box[3] - clip->box[1];
    const float rx = maximum(corners->x[0] + corners->x[1], corners->x[2] + corners->x[3]);
    const float ry = maximum(corners->y[0] + corners->y[2], corners->y[1] + corners->y[3]);
    const float scale = minimum(rx > w ? w / rx : 1, ry > h ? h / ry : 1);
    for (unsigned int i = 0; i < 4; ++i) {
        corners->x[i] *= scale;
        corners->y[i] *= scale;
    }
}

unsigned int Focal_Effects_blurPlan(int width, int height, float sigma_x, float sigma_y,
                                    struct Focal_EffectsBlurPass passes[FOCAL_EFFECTS_BLUR_PASSES])
{
    const float sigma = maximum(sigma_x, sigma_y);
    if (sigma <= 0.1f) return 0;
    const float x = sigma_x / sigma, y = sigma_y / sigma;
    if (sigma <= 2.2f) {
        const float d = maximum(0.2f, sigma * 0.7071f);
        passes[0] = passes[1] = (struct Focal_EffectsBlurPass){width, height, d * x, d * y};
        return 2;
    }

    unsigned int levels = 1;
    float d = maximum(0.45f, minimum(1.05f, sigma * 0.315f));
    if (sigma > 16.5f) {
        levels = 4;
        d = maximum(0.50f, minimum(1.15f, sigma * 0.036f));
    } else if (sigma > 8.5f) {
        levels = 3;
        d = maximum(0.50f, minimum(1.15f, sigma * 0.075f));
    } else if (sigma > 4.5f) {
        levels = 2;
        d = maximum(0.50f, minimum(1.10f, sigma * 0.148f));
    }
    unsigned int count = 0;
    int w = width, h = height;
    do {
        w = (w + 1) / 2;
        h = (h + 1) / 2;
        passes[count++] = (struct Focal_EffectsBlurPass){w, h, d * x, d * y};
    } while (count < levels && (w > 1 || h > 1));
    levels = count;
    passes[count++] = (struct Focal_EffectsBlurPass){w, h, 0.48f * x, 0.48f * y};
    for (unsigned int i = levels - 1; i > 0; --i) passes[count++] = passes[i - 1];
    passes[count++] = (struct Focal_EffectsBlurPass){width, height, d * x, d * y};
    passes[count++] = (struct Focal_EffectsBlurPass){width, height, 0.5f * x, 0.5f * y};
    return count;
}
