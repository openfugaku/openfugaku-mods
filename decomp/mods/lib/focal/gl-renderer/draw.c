#include "xt20_crumbs.h"
#include "api.h"
#include "atlas.h"
#include "custom.h"
#include "focal_layer_gl.h"
#include "quad.h"
#include "focal_batch_textures.h"
#include "focal_layer_gl_occlusion.h"
#include "fm_gl_display.h"
#include "x70_gles.h"
#include <string.h>

#include "fm_log.h"
#include "x70mod.h"

/* Drawing turns the batch into as few draw calls as its paint allows.
 *
 * Each quad is reduced to the parts of it inside its span's clip and the
 * damage that later opaque covers leave visible. A quad whose texels map one
 * to one onto pixels along an axis, or that samples one texel along it, is
 * cut on that axis by moving its corners and texture coordinates, which
 * samples exactly the texels a scissor would keep. Cut parts go to free vertex
 * slots after the batch's quads. A quad that cannot be cut draws whole under
 * a scissor.
 *
 * Parts with the same state (texture, blending, paint and scissor) share one
 * draw call. A part joins an earlier call only when no call between them
 * overlaps it, so every pixel still receives its paint in batch order. The
 * parts are copied in call order to the vertex slots after the cut parts, and
 * only those are uploaded; the GL index buffer lists every slot in order.
 *
 * A plan holds FOCAL_LAYER_GL_DRAWS calls. A frame that needs more is planned
 * in chunks: when the calls are full, the chunk's parts are copied to the
 * slots after it and planning goes on after them. Every chunk paints before
 * the next, so batch order holds, and occlusion is the whole batch's. The
 * frame is planned once to place every chunk and upload them together, then
 * again to issue each chunk as it fills. A frame whose parts and cuts do not
 * fit the vertex slots, or that has a custom drawer, draws its quads whole,
 * in batch order, under their clips. */

enum { NO_ITEM = 0xffffu };

struct state {
    unsigned int texture, solid, uniform;
    unsigned char rgba[4];
    struct FM_Rect scissor;
};

/* GL state already set while issuing the calls of one frame. */
struct issued {
    unsigned int bound_texture, texture_scale, client_color, paint_valid;
    unsigned int textured, blending;
    unsigned char paint[4];
};

static void reset_issued(struct issued *gl)
{
    *gl = (struct issued){.client_color = 1, .textured = 1, .blending = 1};
}

static int minimum(int a, int b) { return a < b ? a : b; }
static int maximum(int a, int b) { return a > b ? a : b; }

static float paint_component(unsigned char value)
{
    /* Stock quantizes current paint by truncation; select the byte bin center. */
    return value == 255 ? 1.0f : ((float)value + 0.5f) * (1.0f / 255.0f);
}

static unsigned int area(struct FM_Rect r)
{
    return FM_Rect_empty(r) ? 0u :
        (unsigned int)(r.right - r.left) * (unsigned int)(r.bottom - r.top);
}

static struct FM_Rect quad_bounds(const struct Focal_LayerGLVertex *v)
{
    struct FM_Rect r = {
        minimum(v[0].x, v[2].x), minimum(v[0].y, v[2].y),
        maximum(v[0].x, v[2].x), maximum(v[0].y, v[2].y),
    };
    return r;
}

/* Colors are four bytes; comparing and copying them inline avoids a library
 * call per quad. */
static int same_rgba(const unsigned char *a, const unsigned char *b)
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

static void copy_rgba(unsigned char *destination, const unsigned char *source)
{
    destination[0] = source[0];
    destination[1] = source[1];
    destination[2] = source[2];
    destination[3] = source[3];
}

static int uniform_paint(const struct Focal_LayerGLVertex *vertices)
{
    const uint32_t paint = vertices[0].paint;
    return vertices[1].paint == paint && vertices[2].paint == paint && vertices[3].paint == paint;
}

static int solid_quad(const struct Focal_LayerGLVertex *v)
{
    unsigned int i;
    for (i = 0; i < 4; ++i)
        if (v[i].u != 1 || v[i].v != 1) return 0;
    return 1;
}

static int span_drawable(const struct Focal_LayerGLSpan *span,
                         const struct x70_vector_atlases *vectors)
{
    unsigned int texture = span->texture;
    if (texture >= FOCAL_LAYER_GL_VECTOR_TEXTURE &&
        texture < FOCAL_LAYER_GL_VECTOR_TEXTURE + X70_VECTORS_PAGES * X70_VECTOR_ATLASES) {
        unsigned int page = texture - FOCAL_LAYER_GL_VECTOR_TEXTURE;
        const struct x70_vectors *cache = x70_vector_atlas(vectors, page);
        return cache && cache->textures[page % X70_VECTORS_PAGES];
    }
    return texture < FOCAL_LAYER_GL_VECTOR_TEXTURE;
}

/* The draw state of quad `quad` from span `span` under `scissor`. Opaque solid
 * rectangles need neither a texture sample nor blending. Translucent ones
 * sample the shape atlas's solid tile, so they share calls with shapes. */
static void quad_state(const struct Focal_LayerGL *batch,
                       const struct Focal_LayerGLSpan *span, unsigned int quad,
                       const struct FM_Rect *scissor, unsigned int shaded,
                       struct state *state)
{
    const struct Focal_LayerGLVertex *v = &batch->vertices[quad * 4];
    state->uniform = !shaded || uniform_paint(v);
    state->solid = !span->texture && solid_quad(v) && state->uniform &&
        v->rgba[3] == 255;
    state->texture = state->solid ? 0u : span->texture;
    if (state->uniform) copy_rgba(state->rgba, v->rgba);
    else copy_rgba(state->rgba, (const unsigned char[4]){0, 0, 0, 0});
    state->scissor = *scissor;
}

static void call_state(const struct Focal_LayerGLDraw *call, struct state *state)
{
    state->texture = call->texture;
    state->solid = call->solid;
    state->uniform = call->uniform;
    copy_rgba(state->rgba, call->rgba);
    state->scissor = FM_Rect_fromBox(call->scissor);
}

/* Whether `call` already draws with `state`. */
static int call_has_state(const struct Focal_LayerGLDraw *call, const struct state *state)
{
    return call->texture == state->texture && call->solid == state->solid &&
        call->uniform == state->uniform && same_rgba(call->rgba, state->rgba) &&
        FM_Rect_equal(FM_Rect_fromBox(call->scissor), state->scissor);
}

static int same_state(const struct state *a, const struct state *b)
{
    return a->texture == b->texture && a->solid == b->solid &&
        a->uniform == b->uniform && same_rgba(a->rgba, b->rgba) &&
        FM_Rect_equal(a->scissor, b->scissor);
}

/* Whether a texture coordinate stays exact when an edge moves along an axis:
 * one texel per pixel, or one texel throughout. */
static int exact_axis(int position0, int position1, int texel0, int texel1)
{
    int texels = texel1 - texel0, pixels = position1 - position0;
    if (texels < 0) texels = -texels;
    if (pixels < 0) pixels = -pixels;
    return !texels || texels == pixels;
}

/* The planner cuts an axis only at one texel per pixel or with constant
 * texels. An uncut axis uses the endpoints even when it is scaled. */
static int texel_at(int position, int position0, int position1,
                    int texel0, int texel1)
{
    if (texel1 == texel0) return texel0;
    if (position == position1) return texel1;
    const int offset = position - position0;
    return texel0 + ((position1 < position0) == (texel1 < texel0) ? offset : -offset);
}

/* Write quad `source` cut to `part` into vertex slot `slot`, keeping its
 * orientation. */
static void cut_quad(struct Focal_LayerGL *batch, unsigned int source,
                     unsigned int slot, const struct FM_Rect *part)
{
    const struct Focal_LayerGLVertex *v = &batch->vertices[source * 4];
    struct Focal_LayerGLVertex *out = &batch->vertices[slot * 4];
    int x0 = v[0].x <= v[1].x ? part->left : part->right;
    int x1 = v[0].x <= v[1].x ? part->right : part->left;
    int y0 = v[0].y <= v[3].y ? part->top : part->bottom;
    int y1 = v[0].y <= v[3].y ? part->bottom : part->top;
    int u0 = texel_at(x0, v[0].x, v[1].x, v[0].u, v[1].u);
    int u1 = texel_at(x1, v[0].x, v[1].x, v[0].u, v[1].u);
    int t0 = texel_at(y0, v[0].y, v[3].y, v[0].v, v[3].v);
    int t1 = texel_at(y1, v[0].y, v[3].y, v[0].v, v[3].v);
    store_quad(out, x0, y0, x1, y1, u0, t0, u1, t1, v[0].paint, v[0].paint, 0);
}

struct plan {
    struct Focal_LayerGL *batch;
    const struct Focal_LayerGLOcclusion *occlusion;
    const struct FM_Rect *regions;
    unsigned int region_count, items, slots;
    /* Full chunks so far, and the first slot their parts were copied to. */
    unsigned int chunks, first_copied;
    struct FM_Rect screen, bound;
    /* Set on the second planning: each full chunk is issued with this state. */
    struct issued *gl;
    int height;
};

static void write_plan_vertices(struct Focal_LayerGL *batch, unsigned int base);
static void issue_plan(struct issued *gl, struct Focal_LayerGL *batch, int height);

/* Close a full chunk: copy its parts to the slots after the cut parts and
 * keep those slots, then issue it when planning for submission. Return -1
 * when the parts do not fit. */
static int close_chunk(struct plan *plan)
{
    struct Focal_LayerGL *batch = plan->batch;
    const unsigned int base = batch->quads + plan->slots;
    if (base + plan->items > FOCAL_LAYER_GL_QUADS) return -1;
    write_plan_vertices(batch, base);
    if (plan->gl) issue_plan(plan->gl, batch, plan->height);
    if (!plan->chunks++) plan->first_copied = base;
    plan->slots += plan->items;
    plan->items = 0;
    batch->draw_count = 0;
    return 0;
}

/* Items a blocking call may have before its quads are not checked one by
 * one; its bounding rectangle stands for them. */
#define PRECISE_OVERLAP_ITEMS 32u

/* Whether a quad call `call` submits overlaps `drawn`. Each item paints at most
 * its quad's rectangle under the call's scissor; a call with many items is
 * judged by its bounding rectangle. */
static int call_overlaps(const struct Focal_LayerGL *batch,
                         const struct Focal_LayerGLDraw *call,
                         const struct FM_Rect *drawn)
{
    struct FM_Rect bounds = FM_Rect_fromBox(call->bounds), scissor;
    unsigned int item;
    if (!FM_Rect_overlaps(bounds, *drawn)) return 0;
    if (call->count > PRECISE_OVERLAP_ITEMS) return 1;
    scissor = FM_Rect_fromBox(call->scissor);
    for (item = call->first; item != NO_ITEM; item = batch->items[item].next) {
        struct FM_Rect painted = FM_Rect_intersect(
            quad_bounds(&batch->vertices[batch->items[item].quad * 4]), scissor);
        if (FM_Rect_overlaps(painted, *drawn)) return 1;
    }
    return 0;
}

struct planned_span {
    const struct Focal_LayerGLSpan *span;
    struct FM_Rect clip;
    unsigned int shaded;
};

/* File quad `quad`, drawn over `drawn`, into a draw call, with the state of
 * batch quad `source`: the latest call with that state, unless a call after it
 * paints a pixel of `drawn`. Return -1 when the plan is full. */
static int add_item(struct plan *plan, const struct planned_span *span,
                    unsigned int quad, unsigned int source,
                    const struct FM_Rect *drawn,
                    const struct FM_Rect *scissor)
{
    struct Focal_LayerGL *batch = plan->batch;
    struct Focal_LayerGLDraw *call = 0;
    struct state state;
    unsigned int i = batch->draw_count;
    if (plan->items >= FOCAL_LAYER_GL_QUADS) return -1;
    quad_state(batch, span->span, source, scissor, span->shaded, &state);
    while (i) {
        struct Focal_LayerGLDraw *candidate = &batch->draws[--i];
        /* Rectangles of different colors stay in separate calls: stock's
         * vertex color path scales bytes by a float24 1/255 and truncates,
         * drawing each channel one level dark (255 as 254). */
        if (call_has_state(candidate, &state)) { call = candidate; break; }
        if (call_overlaps(batch, candidate, drawn)) break;
    }
    if (call) {
        FM_Rect_toBox(call->bounds, FM_Rect_join(FM_Rect_fromBox(call->bounds), *drawn));
        batch->items[call->last].next = (unsigned short)plan->items;
    } else {
        if (batch->draw_count >= FOCAL_LAYER_GL_DRAWS && close_chunk(plan)) return -1;
        call = &batch->draws[batch->draw_count++];
        call->texture = (unsigned short)state.texture;
        call->solid = (unsigned char)state.solid;
        call->uniform = (unsigned char)state.uniform;
        copy_rgba(call->rgba, state.rgba);
        FM_Rect_toBox(call->bounds, *drawn);
        FM_Rect_toBox(call->scissor, *scissor);
        call->first = (unsigned short)plan->items;
        call->count = 0;
        call->pixels = 0;
    }
    call->last = (unsigned short)plan->items;
    ++call->count;
    call->pixels += area(*drawn);
    batch->items[plan->items].quad = (unsigned short)quad;
    batch->items[plan->items].next = NO_ITEM;
    ++plan->items;
    return 0;
}

/* Plan the visible parts of one quad. Return -1 when the plan is full. */
static int plan_quad(struct plan *plan, const struct planned_span *span, unsigned int quad)
{
    struct Focal_LayerGL *batch = plan->batch;
    const struct Focal_LayerGLVertex *v = &batch->vertices[quad * 4];
    const struct FM_Rect bounds = quad_bounds(v);
    const struct FM_Rect shown = FM_Rect_intersect(bounds, span->clip);
    struct FM_Rect visible[FOCAL_LAYER_GL_VISIBLE_RECTS];
    unsigned int region, piece, count;
    if (FM_Rect_empty(shown)) return 0;
    for (region = 0; region < plan->region_count; ++region) {
        struct FM_Rect part = FM_Rect_intersect(shown, plan->regions[region]);
        if (FM_Rect_empty(part)) continue;
        count = Focal_LayerGL_visible(plan->occlusion, quad + 1u, &part, visible);
        for (piece = 0; piece < count; ++piece) {
            const struct FM_Rect *p = &visible[piece];
            int whole_x = p->left == bounds.left && p->right == bounds.right;
            int whole_y = p->top == bounds.top && p->bottom == bounds.bottom;
            if (whole_x && whole_y) {
                if (add_item(plan, span, quad, quad, p, &plan->bound)) return -1;
            } else if (batch->quads + plan->slots < FOCAL_LAYER_GL_QUADS &&
                       (whole_x || exact_axis(v[0].x, v[1].x, v[0].u, v[1].u)) &&
                       (whole_y || exact_axis(v[0].y, v[3].y, v[0].v, v[3].v)) &&
                       (!span->shaded || uniform_paint(v))) {
                unsigned int slot = batch->quads + plan->slots++;
                cut_quad(batch, quad, slot, p);
                if (add_item(plan, span, slot, quad, p, &plan->bound)) return -1;
            } else {
                /* The scissor preserves corner colors and texel interpolation.
                 * Later covers paint over what the full quad leaves beneath them. */
                if (add_item(plan, span, quad, quad, &part, &part)) return -1;
                break;
            }
        }
    }
    return 0;
}

static int plan_frame(struct plan *plan, const struct x70_vector_atlases *vectors)
{
    struct Focal_LayerGL *batch = plan->batch;
    unsigned int i, quad;
    plan->items = plan->slots = plan->chunks = 0;
    batch->draw_count = 0;
    for (i = 0; i < batch->span_count; ++i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[i];
        if (!span_drawable(span, vectors)) continue;
        const struct planned_span planned = {
            .span = span,
            .clip = FM_Rect_intersect(FM_Rect_fromBox(span->clip), plan->screen),
            .shaded = batch->shaded_spans[i / 32u] & (1u << (i % 32u)),
        };
        if (FM_Rect_empty(planned.clip)) continue;
        for (quad = span->first; quad < span->first + span->count; ++quad)
            if (plan_quad(plan, &planned, quad)) return -1;
    }
    return 0;
}

/* The damage as disjoint screen rectangles and their bounding rectangle. */
static unsigned int damage_regions(const struct FM_GLDamage *damage,
                                   const struct FM_Rect *screen,
                                   struct FM_Rect *regions,
                                   struct FM_Rect *bound)
{
    unsigned int i, count = 0;
    if (!damage) {
        regions[0] = *bound = *screen;
        return 1;
    }
    *bound = FM_Rect_intersect((struct FM_Rect){
        damage->left, damage->top, damage->right, damage->bottom}, *screen);
    if (!damage->count) {
        regions[0] = *bound;
        return FM_Rect_empty(*bound) ? 0u : 1u;
    }
    for (i = 0; i < damage->count && i < FM_GL_DAMAGE_RECTS; ++i) {
        regions[count] = FM_Rect_intersect(damage->rectangles[i], *bound);
        if (!FM_Rect_empty(regions[count])) ++count;
    }
    return count;
}

/* Copy the planned calls' quads in call order to the slots from `base`. */
static void write_plan_vertices(struct Focal_LayerGL *batch, unsigned int base)
{
    unsigned int i, written = base, item;
    for (i = 0; i < batch->draw_count; ++i) {
        struct Focal_LayerGLDraw *call = &batch->draws[i];
        call->offset = (unsigned short)written;
        for (item = call->first; item != NO_ITEM; item = batch->items[item].next)
            memcpy(&batch->vertices[written++ * 4u],
                   &batch->vertices[batch->items[item].quad * 4u],
                   4u * sizeof batch->vertices[0]);
    }
}

/* The fallback when the plan is full: visible quads whole, in batch order,
 * each span under its clip and the damage's bounding rectangle. */
static int sequential_quad(const struct plan *plan,
                           const struct Focal_LayerGLSpan *span, unsigned int quad,
                           struct FM_Rect *drawn,
                           struct FM_Rect *scissor)
{
    struct FM_Rect visible[FOCAL_LAYER_GL_VISIBLE_RECTS], clip = {
        span->clip[0], span->clip[1], span->clip[2], span->clip[3],
    };
    *scissor = FM_Rect_intersect(FM_Rect_intersect(clip, plan->screen), plan->bound);
    *drawn = FM_Rect_intersect(quad_bounds(&plan->batch->vertices[quad * 4]), *scissor);
    return !FM_Rect_empty(*drawn) &&
        Focal_LayerGL_visible(plan->occlusion, quad + 1u, drawn, visible);
}

/* Scissor rectangles are layout pixels; a band view scales and offsets them
 * into the display viewport. */
static void view_scissor(const struct Focal_LayerGL *batch, int height, const short rect[4])
{
    const struct Focal_GLTarget *target = batch->target;
    if (target) {
        const struct FM_Rect clip = FM_Rect_intersect(FM_Rect_fromBox(rect), target->box);
        if (FM_Rect_empty(clip)) gles_scissor(0, 0, 0, 0);
        else gles_scissor(clip.left - target->box.left, target->box.bottom - clip.bottom,
                          clip.right - clip.left, clip.bottom - clip.top);
        return;
    }
    if (!batch->view_scale_width || batch->view_band_bottom <= batch->view_band_top) {
        gles_scissor(rect[0], batch->view_top_first ? rect[1] : height - rect[3],
                     rect[2] - rect[0], rect[3] - rect[1]);
        return;
    }
    const int viewport_width = batch->viewport_width ? batch->viewport_width : batch->view_scale_width;
    const int viewport_height = batch->view_band_height;
    const float scale_x = (float)viewport_width / (float)batch->view_scale_width;
    const float scale_y = (float)viewport_height /
        (float)(batch->view_band_bottom - batch->view_band_top);
    const int left = (int)((float)rect[0] * scale_x + 0.5f);
    const int right = (int)((float)rect[2] * scale_x + 0.5f);
    int bottom = batch->viewport_y +
        (int)((float)(batch->view_band_bottom - rect[3]) * scale_y + 0.5f);
    int top = batch->viewport_y +
        (int)((float)(batch->view_band_bottom - rect[1]) * scale_y + 0.5f);
    if (batch->view_scissor_top) {
        if (bottom < batch->view_scissor_bottom) bottom = batch->view_scissor_bottom;
        if (top > batch->view_scissor_top) top = batch->view_scissor_top;
    }
    gles_scissor(left, bottom, right - left, top > bottom ? top - bottom : 0);
}

/* Set the GL state for one call and submit `count` quads from `offset` in
 * the index buffer. */
static void issue(struct issued *gl, const struct Focal_LayerGL *batch,
                  const struct state *state,
                  unsigned int offset, unsigned int count, unsigned int pixels,
                  int height)
{
    unsigned int solid = state->solid, uniform = state->uniform;
    if (gl->textured == solid) {
        if (solid) gles_disable(GL_TEXTURE_2D);
        else gles_enable(GL_TEXTURE_2D);
        gl->textured = !solid;
    }
    if (gl->blending == solid) {
        if (solid) gles_disable(GL_BLEND);
        else gles_enable(GL_BLEND);
        gl->blending = !solid;
    }
    if (!solid) {
        unsigned int size;
        unsigned int name = Focal_LayerGL_texture(batch, state->texture, &size);
        if (name != gl->bound_texture) {
            gles_bind_texture(GL_TEXTURE_2D, name);
            gl->bound_texture = name;
        }
        if (size != gl->texture_scale) {
            gles_matrix_mode(GL_TEXTURE);
            gles_load_identity();
            gles_scale_float(1.0f / (float)size, 1.0f / (float)size, 1);
            gles_matrix_mode(GL_MODELVIEW);
            gl->texture_scale = size;
        }
    }
    if (gl->client_color != !uniform) {
        if (uniform) gles_disable_client_state(GL_COLOR_ARRAY);
        else gles_enable_client_state(GL_COLOR_ARRAY);
        gl->client_color = !uniform;
    }
    if (!uniform) gl->paint_valid = 0;
    if (uniform && (!gl->paint_valid || !same_rgba(gl->paint, state->rgba))) {
        copy_rgba(gl->paint, state->rgba);
        gles_color4_float(paint_component(gl->paint[0]), paint_component(gl->paint[1]),
                          paint_component(gl->paint[2]), paint_component(gl->paint[3]));
        gl->paint_valid = 1;
    }
    ++Focal_LayerGLWorkload.draw_calls;
    if (solid) Focal_LayerGLWorkload.filled_pixels += pixels;
    else Focal_LayerGLWorkload.blended_pixels += pixels;
    view_scissor(batch, height, (const short[4]){state->scissor.left, state->scissor.top,
        state->scissor.right, state->scissor.bottom});
    gles_draw_elements(GL_TRIANGLES, (int)count * 6, GL_UNSIGNED_SHORT,
                       (const void *)(offset * 6u * sizeof(unsigned short)));
}

static void setup_state(const struct Focal_LayerGL *batch, int width, int height)
{
    const struct Focal_GLTarget *target = batch->target;
    /* Reset fixed-function state the custom drawer may have changed. */
    int units = 1, planes = 0;
    gles_get_integer(0x84e2u, &units); /* GL_MAX_TEXTURE_UNITS */
    for (int unit = 1; unit < units; ++unit) {
        gles_active_texture(GL_TEXTURE0 + (unsigned int)unit);
        gles_disable(GL_TEXTURE_2D);
        gles_client_active_texture(GL_TEXTURE0 + (unsigned int)unit);
        gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    }
    gles_get_integer(0x0d32u, &planes); /* GL_MAX_CLIP_PLANES */
    for (int plane = 0; plane < planes; ++plane) gles_disable(0x3000u + (unsigned int)plane);
    gles_active_texture(GL_TEXTURE0);
    gles_color_mask(1, 1, 1, 1);
    gles_pixel_store(GL_UNPACK_ALIGNMENT, 4);
    gles_blend_equation(0x8006u); /* GL_FUNC_ADD */
    gles_shade_model(GL_SMOOTH);
    gles_enable(0x0bd0u); /* GL_DITHER, the GLES default */
    gles_disable(0x0bc0u); /* GL_ALPHA_TEST */
    gles_disable(GL_STENCIL_TEST);
    gles_disable(0x0bf2u); /* GL_COLOR_LOGIC_OP */
    gles_disable(0x8037u); /* GL_POLYGON_OFFSET_FILL */
    gles_disable(0x809eu); /* GL_SAMPLE_ALPHA_TO_COVERAGE */
    gles_disable(0x80a0u); /* GL_SAMPLE_COVERAGE */
    gles_disable_client_state(GL_NORMAL_ARRAY);
    gles_disable(GL_POINT_SPRITE_OES);
    gles_matrix_mode(GL_TEXTURE);
    gles_load_identity();
    int viewport_width = batch->viewport_width ? batch->viewport_width : width;
    int viewport_height = batch->viewport_height ? batch->viewport_height : height;
    if (target) {
        const struct FM_Rect *box = &target->box;
        gles_viewport(0, 0, box->right - box->left, box->bottom - box->top);
        gles_matrix_mode(GL_PROJECTION);
        gles_load_identity();
        gles_ortho_float((float)box->left, (float)box->right,
                         (float)box->bottom, (float)box->top, -1, 1);
    } else {
        gles_viewport(0, 0, viewport_width, viewport_height);
        gles_matrix_mode(GL_PROJECTION);
        gles_load_identity();
        /* The visible region starts at GL (0, 0) even if the texture is padded. */
        if (batch->view_scale_width && batch->view_band_bottom > batch->view_band_top) {
            /* Stock GLES projects over the backing extent. Map the band into
             * its lower rows, leaving the unexported padding above it. */
            const float rows_per_pixel =
                (float)(batch->view_band_bottom - batch->view_band_top) / batch->view_band_height;
            const float bottom = batch->view_band_bottom + batch->viewport_y * rows_per_pixel;
            gles_ortho_float(0, (float)batch->view_scale_width, bottom,
                             bottom - viewport_height * rows_per_pixel, -1, 1);
        } else if (batch->view_top_first)
            gles_ortho_float(0, (float)viewport_width, 0, (float)viewport_height, -1, 1);
        else
            gles_ortho_float(0, (float)viewport_width, (float)height,
                             (float)(height - viewport_height), -1, 1);
    }
    gles_matrix_mode(GL_MODELVIEW);
    gles_load_identity();
    gles_disable(GL_DEPTH_TEST);
    gles_disable(GL_LIGHTING);
    gles_disable(GL_FOG);
    gles_disable(GL_CULL_FACE);
    gles_enable(GL_BLEND);
    gles_blend_func_separate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gles_enable(GL_TEXTURE_2D);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    gles_client_active_texture(GL_TEXTURE0);
    gles_bind_buffer(GL_ARRAY_BUFFER, batch->buffers[0]);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, batch->buffers[1]);
    gles_vertex_pointer(2, GL_SHORT, sizeof(struct Focal_LayerGLVertex),
        (const void *)__builtin_offsetof(struct Focal_LayerGLVertex, x));
    gles_tex_coord_pointer(2, GL_SHORT, sizeof(struct Focal_LayerGLVertex),
        (const void *)__builtin_offsetof(struct Focal_LayerGLVertex, u));
    gles_color_pointer(4, GL_UNSIGNED_BYTE, sizeof(struct Focal_LayerGLVertex),
        (const void *)__builtin_offsetof(struct Focal_LayerGLVertex, rgba));
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_enable_client_state(GL_COLOR_ARRAY);
    gles_enable(GL_SCISSOR_TEST);
 }

static int issue_custom(struct issued *gl, struct Focal_LayerGL *batch,
                        const struct Focal_LayerGLSpan *span, int width, int height)
{
    const struct Focal_LayerGLCommand *command = &batch->custom[span->first];
    unsigned int id = command->id;
    if (!id || id > Focal_LayerGL_customCount || !Focal_LayerGL_customEnabled(id - 1u)) return 0;
    const struct Focal_LayerGLCustom *custom = &Focal_LayerGL_customRegistry[id - 1u];
    const uint32_t bit = 1u << (id - 1u);
    if (!custom->draw || (batch->custom_failed & bit)) return 0;
    const struct FM_Rect clip = FM_Rect_intersect(FM_Rect_fromBox(command->frame.scissor), batch->drawn_bound);
    if (FM_Rect_empty(clip)) return 0;
    if (!(batch->custom_live & bit)) {
        if (custom->create && custom->create(custom->context) < 0) {
            batch->custom_failed |= bit;
            FM_Log_text("Focal custom create failed", id);
            setup_state(batch, width, height);
            reset_issued(gl);
            return 0;
        }
        batch->custom_live |= bit;
    }
    struct Focal_LayerGLCustomFrame frame = command->frame;
    FM_Rect_toBox(frame.scissor, clip);
    frame.width = width;
    frame.height = height;
    frame.batch = batch;
    gles_enable(GL_SCISSOR_TEST);
    view_scissor(batch, height, frame.scissor);
    const int result = custom->draw(custom->context, &frame);
    if (result < 0) FM_Log_text("Focal custom draw failed", id);
    setup_state(batch, width, height);
    reset_issued(gl);
    return result;
}

static void issue_plan(struct issued *gl, struct Focal_LayerGL *batch, int height)
{
    for (unsigned int i = 0; i < batch->draw_count; ++i) {
        const struct Focal_LayerGLDraw *call = &batch->draws[i];
        struct state state;
        call_state(call, &state);
        issue(gl, batch, &state, call->offset, call->count, call->pixels, height);
    }
}

/* Issue the sequential fallback: runs of consecutive quads with one state. */
static __attribute__((noinline)) int issue_sequential(struct issued *gl, struct Focal_LayerGL *batch,
                            const struct plan *plan, int width, int height)
{
    struct state run, state;
    unsigned int i, quad, first = 0, end = 0, pixels = 0, open = 0;
    for (i = 0; i < batch->span_count; ++i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[i];
        if (span->texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) {
            if (open) { issue(gl, batch, &run, first, end - first, pixels, height); open = 0; }
            if (issue_custom(gl, batch, span, width, height) < 0) return -1;
            continue;
        }
        if (!span_drawable(span, batch->draw_vectors)) continue;
        const unsigned int shaded = batch->shaded_spans[i / 32u] & (1u << (i % 32u));
        for (quad = span->first; quad < span->first + span->count; ++quad) {
            struct FM_Rect drawn, scissor;
            if (!sequential_quad(plan, span, quad, &drawn, &scissor)) continue;
            quad_state(batch, span, quad, &scissor, shaded, &state);
            if (open && (quad != end || !same_state(&run, &state))) {
                issue(gl, batch, &run, first, end - first, pixels, height);
                open = 0;
            }
            if (!open) {
                run = state;
                first = quad;
                pixels = 0;
                open = 1;
            }
            pixels += area(drawn);
            end = quad + 1u;
        }
    }
    if (open) issue(gl, batch, &run, first, end - first, pixels, height);
    return 0;
}

/* Every slot's two triangles, in slot order. The chunks use a small stack
 * buffer so a recreated context keeps the already-built batch. */
static void create_quad_buffers(struct Focal_LayerGL *batch)
{
    unsigned short indices[32u * 6u];
    gles_bind_buffer(GL_ARRAY_BUFFER, batch->buffers[0]);
    gles_buffer_data(GL_ARRAY_BUFFER,
        FOCAL_LAYER_GL_QUADS * 4u * sizeof batch->vertices[0], 0, GL_DYNAMIC_DRAW);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, batch->buffers[1]);
    gles_buffer_data(GL_ELEMENT_ARRAY_BUFFER,
        FOCAL_LAYER_GL_QUADS * 6u * sizeof indices[0], 0, GL_STATIC_DRAW);
    _Static_assert(FOCAL_LAYER_GL_QUADS % 32u == 0, "index chunks fill the buffer");
    for (unsigned int first = 0; first < FOCAL_LAYER_GL_QUADS; first += 32u) {
        for (unsigned int i = 0; i < 32u; ++i)
            Focal_Batch_quadIndices(&indices[i * 6u], first + i);
        gles_buffer_sub_data(GL_ELEMENT_ARRAY_BUFFER, first * 6u * sizeof indices[0],
                             sizeof indices, indices);
    }
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

int Focal_LayerGL_create(struct Focal_LayerGL *batch)
{
    unsigned int i;
    gles_active_texture(GL_TEXTURE0);
    gles_gen_textures(1 + X70_GLYPHS_PAGES, batch->textures);
    for (i = 0; i < 1 + X70_GLYPHS_PAGES; ++i) {
        if (batch->textures[i]) continue;
        gles_delete_textures(1 + X70_GLYPHS_PAGES, batch->textures);
        for (i = 0; i < 1 + X70_GLYPHS_PAGES; ++i)
            batch->textures[i] = 0;
        return -1;
    }
    gles_bind_texture(GL_TEXTURE_2D, batch->textures[0]);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gles_tex_image2d(GL_TEXTURE_2D, 0, GL_ALPHA, FOCAL_LAYER_GL_ATLAS, FOCAL_LAYER_GL_ATLAS,
                     0, GL_ALPHA, GL_UNSIGNED_BYTE, batch->atlas);
    batch->shapes_uploaded = batch->shape_count;
    batch->glyph_allocated = batch->glyph_uploaded = 0;
    /* Reserve the first spill page before popup layouts add their artwork. */
    if (X70_GLYPHS_PAGES > 1) {
        gles_bind_texture(GL_TEXTURE_2D, batch->textures[2]);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gles_tex_image2d(GL_TEXTURE_2D, 0, GL_ALPHA,
                         X70_GLYPHS_PAGE, X70_GLYPHS_PAGE, 0,
                         GL_ALPHA, GL_UNSIGNED_BYTE, 0);
        batch->glyph_allocated |= 2u;
    }
    gles_gen_buffers(2, batch->buffers);
    if (!batch->buffers[0] || !batch->buffers[1]) {
        Focal_LayerGL_destroy(batch);
        return -1;
    }
    create_quad_buffers(batch);
    return 0;
}

/* 1 on a body that does not cache the graphics pool, where the atlas pages lie (target fact,
 * lib/memory/xp4/graphics). The driver reads its source texel by texel, each time from memory; rows copied to
 * the stack first are read in bursts. */
#ifndef FM_GRAPHICS_POOL_UNCACHED
#define FM_GRAPHICS_POOL_UNCACHED 0
#endif
#define GLYPH_UPLOAD_PART_ROWS 64u /* of a large upload in parts, between two calls of between_uploads */

/* Pack small changes without transferring the untouched atlas columns.
 * Eight-pixel row alignment honors every legal GL unpack alignment. Larger
 * changes use the source's existing full-width stride, without scratch
 * where the CPU caches the pages. */
static void upload_glyph_pixels(const struct Focal_LayerGL *batch, const unsigned char *page, unsigned int left,
    unsigned int top, unsigned int right, unsigned int bottom)
{
    unsigned char compact[2048];
    left &= ~7u;
    right = (right + 7u) & ~7u;
    const unsigned int width = right - left, rows = bottom - top;
    if (width && width < X70_GLYPHS_PAGE && width * rows <= sizeof compact) {
        for (unsigned int row = 0; row < rows; ++row)
            memcpy(compact + row * width, page + (top + row) * X70_GLYPHS_PAGE + left, width);
        gles_tex_sub_image2d(GL_TEXTURE_2D, 0, (int)left, (int)top,
            (int)width, (int)rows, GL_ALPHA, GL_UNSIGNED_BYTE, compact);
        Focal_LayerGLWorkload.glyph_bytes += width * rows;
    } else {
        const unsigned int most = FM_GRAPHICS_POOL_UNCACHED ? sizeof compact / X70_GLYPHS_PAGE : rows;
        for (unsigned int row = 0, count; row < rows; row += count) {
            const unsigned char *source = page + (top + row) * X70_GLYPHS_PAGE;
            count = rows - row < most ? rows - row : most;
            if (FM_GRAPHICS_POOL_UNCACHED) source = memcpy(compact, source, count * X70_GLYPHS_PAGE);
            if (row && row % GLYPH_UPLOAD_PART_ROWS == 0 && batch->between_uploads) batch->between_uploads();
            gles_tex_sub_image2d(GL_TEXTURE_2D, 0, 0, (int)(top + row),
                X70_GLYPHS_PAGE, (int)count, GL_ALPHA, GL_UNSIGNED_BYTE, source);
        }
        Focal_LayerGLWorkload.glyph_bytes += X70_GLYPHS_PAGE * rows;
    }
}

static void upload_glyphs(struct Focal_LayerGL *batch, struct x70_glyphs *glyphs)
{
    unsigned int i;
    for (i = 0; i < X70_GLYPHS_PAGES; ++i) {
        unsigned int bit = 1u << i;
        unsigned int first, last, left, right;
        /* Pages holding nothing need no texture until a glyph lands. */
        if (!glyphs->count || (!(glyphs->dirty & bit) &&
            ((batch->glyph_uploaded & bit) ||
             !(glyphs->page_state[i].shelf_y + glyphs->page_state[i].shelf_height))))
            continue;
        first = glyphs->dirty_bounds[i].top;
        last = glyphs->dirty_bounds[i].bottom;
        left = glyphs->dirty_bounds[i].left;
        right = glyphs->dirty_bounds[i].right;
        gles_bind_texture(GL_TEXTURE_2D, batch->textures[i + 1]);
        /* Consume the dirty range before driver calls can yield to UILIB
         * and publish another insertion into this page. */
        glyphs->dirty &= ~bit;
        if (!(batch->glyph_uploaded & bit)) {
            if (!(batch->glyph_allocated & bit)) {
                gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                gles_tex_image2d(GL_TEXTURE_2D, 0, GL_ALPHA,
                                 X70_GLYPHS_PAGE, X70_GLYPHS_PAGE, 0,
                                 GL_ALPHA, GL_UNSIGNED_BYTE, 0);
                batch->glyph_allocated |= bit;
            }
            batch->glyph_uploaded |= bit;
            first = 0;
            last = glyphs->page_state[i].shelf_y + glyphs->page_state[i].shelf_height;
            left = 0;
            right = X70_GLYPHS_PAGE;
        }
        if (last > first) {
            upload_glyph_pixels(batch, glyphs->pages[i], left, first, right, last);
        }
    }
}

void Focal_LayerGL_prepare(struct Focal_LayerGL *batch, struct x70_glyphs *glyphs)
{
    gles_active_texture(GL_TEXTURE0);
    Focal_LayerGL_uploadShapes(batch);
    if (glyphs) upload_glyphs(batch, glyphs);
}

/* Paint transparent black with blending disabled. Use the same vertex
 * upload and fixed-function setup as the ordinary draws. */
static unsigned int write_clear_vertices(struct Focal_LayerGL *batch, unsigned int first,
    const struct FM_Rect *rectangles, unsigned int count)
{
    unsigned int pixels = 0;
    for (unsigned int i = 0; i < count; ++i) {
        const struct FM_Rect *r = &rectangles[i];
        struct Focal_LayerGLVertex *v = &batch->vertices[(first + i) * 4u];
        store_quad(v, r->left, r->top, r->right, r->bottom, 0, 0, 0, 0, 0, 0, 0);
        pixels += area(*r);
    }
    return pixels;
}

static int viewport_damage_floor(float value)
{
    int whole = (int)value;
    if ((float)whole > value) --whole;
    return whole;
}

static int viewport_damage_ceil(float value)
{
    int whole = (int)value;
    if ((float)whole < value) ++whole;
    return whole;
}

static int viewport_damage_clamp(int value, int bound)
{
    if (value < 0) return 0;
    return value > bound ? bound : value;
}

/* Scale a damage description from layout pixels into a native viewport's
 * physical pixels: edges round outward and clamp to the viewport. */
static void viewport_damage_scale(const struct FM_GLDamage *src, struct FM_GLDamage *dst,
                                  float sx, float sy, int viewport_width,
                                  int viewport_height)
{
    unsigned int i, count = src->count;
    dst->left = viewport_damage_clamp(viewport_damage_floor((float)src->left * sx),
                                      viewport_width);
    dst->top = viewport_damage_clamp(viewport_damage_floor((float)src->top * sy),
                                     viewport_height);
    dst->right = viewport_damage_clamp(viewport_damage_ceil((float)src->right * sx),
                                       viewport_width);
    dst->bottom = viewport_damage_clamp(viewport_damage_ceil((float)src->bottom * sy),
                                        viewport_height);
    if (count > FM_GL_DAMAGE_RECTS) count = FM_GL_DAMAGE_RECTS;
    dst->count = count;
    for (i = 0; i < count; ++i) {
        const struct FM_Rect *r = &src->rectangles[i];
        struct FM_Rect *scaled = &dst->rectangles[i];
        scaled->left = viewport_damage_clamp(viewport_damage_floor((float)r->left * sx),
                                             viewport_width);
        scaled->top = viewport_damage_clamp(viewport_damage_floor((float)r->top * sy),
                                            viewport_height);
        scaled->right = viewport_damage_clamp(viewport_damage_ceil((float)r->right * sx),
                                              viewport_width);
        scaled->bottom = viewport_damage_clamp(viewport_damage_ceil((float)r->bottom * sy),
                                               viewport_height);
    }
    dst->opaque = src->opaque;
}

void Focal_LayerGL_viewportDamage(const struct Focal_LayerGL *batch, int width, int height,
                                  const struct FM_GLDamage *damage, struct FM_GLDamage *out)
{
    if (!batch->viewport_scale || !batch->viewport_width || !batch->viewport_height ||
        width <= 0 || height <= 0) {
        *out = *damage;
        return;
    }
    viewport_damage_scale(damage, out, (float)batch->viewport_width / (float)width,
                          (float)batch->viewport_height / (float)height,
                          (int)batch->viewport_width, (int)batch->viewport_height);
}

_Static_assert(FOCAL_LAYER_GL_CUSTOMS <= 32u, "custom drawer masks hold one bit per drawer");

static void discard_custom(struct Focal_LayerGL *batch, uint32_t mask,
                           struct issued *gl, int width, int height)
{
    uint32_t live = batch->custom_live & mask;
    batch->custom_live &= ~mask;
    batch->custom_failed &= ~mask;
    while (live) {
        const unsigned int i = (unsigned int)__builtin_ctz(live);
        live &= live - 1u;
        const struct Focal_LayerGLCustom *custom = &Focal_LayerGL_customRegistry[i];
        if (!custom->destroy) continue;
        custom->destroy(custom->context, batch);
        if (gl) setup_state(batch, width, height);
    }
}

static __attribute__((noinline)) void retire_custom(struct issued *gl, struct Focal_LayerGL *batch,
                                                   int width, int height)
{
    uint32_t retired = batch->custom_live | batch->custom_failed;
    for (unsigned int i = 0; i < batch->custom_count && retired; ++i) {
        const uint32_t id = batch->custom[i].id;
        if (!id || id > Focal_LayerGL_customCount) continue;
        const uint32_t bit = 1u << (id - 1u);
        if ((retired & bit) && Focal_LayerGL_customEnabled(id - 1u)) retired &= ~bit;
    }
    discard_custom(batch, retired, gl, width, height);
}

void Focal_LayerGL_drawSize(const struct Focal_LayerGL *batch, int *width, int *height)
{
    if (!batch->viewport_scale || batch->view_scale_width || !batch->viewport_width ||
        !batch->viewport_height || *width <= 0 || *height <= 0) return;
    *width = (int)batch->viewport_width;
    *height = (int)batch->viewport_height;
}

static int draw_frame(struct Focal_LayerGL *batch, struct x70_glyphs *glyphs,
                       const struct x70_vector_atlases *vectors,
                       const struct Focal_LayerGLOcclusion *occlusion, int width, int height,
                       const struct FM_GLDamage *damage, struct FM_GLDamage *repaint,
                       int clear_band)
{
    struct FM_Rect regions[FM_GL_DAMAGE_RECTS], uncovered[FM_GL_DAMAGE_RECTS];
    struct issued gl = {.client_color = 1, .textured = 1, .blending = 1};
    struct plan plan;
    int planned;
    unsigned int region, clear_count = 0, clear_pixels = 0, base, quads, first_clear;

    struct FM_GLDamage scaled_damage;
    Focal_LayerGLWorkload = (struct Focal_LayerGLWorkload){0};
    batch->painted_known = 0;
    const int screen_width = width, screen_height = height;
    Focal_LayerGL_drawSize(batch, &width, &height);
    if (damage && (width != screen_width || height != screen_height)) {
        /* A native viewport: the screen box, occlusion, GL state and scissor
         * all run in its physical pixels, so bring the damage along. */
        viewport_damage_scale(damage, &scaled_damage, (float)width / (float)screen_width,
                              (float)height / (float)screen_height, width, height);
        damage = &scaled_damage;
    }
    batch->draw_vectors = vectors;
    plan.batch = batch;
    plan.occlusion = occlusion;
    plan.regions = regions;
    plan.screen = (struct FM_Rect){0, 0, width, height};
    plan.region_count = damage_regions(damage, &plan.screen, regions, &plan.bound);
    plan.gl = 0;
    planned = !batch->custom_count && !plan_frame(&plan, vectors) &&
        batch->quads + plan.slots + plan.items <= FOCAL_LAYER_GL_QUADS;
    if (planned) {
        base = batch->quads + plan.slots;
        quads = plan.items;
        write_plan_vertices(batch, base);
        if (plan.chunks) {
            /* Upload every chunk's parts, and the cuts between them, at once. */
            quads += base - plan.first_copied;
            base = plan.first_copied;
        }
    } else {
        batch->draw_count = 0;
        base = 0;
        quads = batch->quads;
    }
    if (repaint) {
        clear_count = Focal_LayerGL_uncoveredDamage(occlusion, batch, width, height, damage, uncovered);
        repaint->opaque = clear_count == 0;
    }
    Focal_LayerGL_prepare(batch, glyphs);
    gles_bind_buffer(GL_ARRAY_BUFFER, batch->buffers[0]);
    first_clear = base + quads;
    if (clear_count && first_clear + clear_count <= FOCAL_LAYER_GL_QUADS) {
        clear_pixels = write_clear_vertices(batch, first_clear, uncovered, clear_count);
        quads += clear_count;
    }
    if (quads)
        gles_buffer_sub_data(GL_ARRAY_BUFFER, base * 4u * sizeof batch->vertices[0],
                            quads * 4u * sizeof batch->vertices[0], &batch->vertices[base * 4u]);
    setup_state(batch, width, height);
    if (clear_band) {
        /* Stock waits for queued GPU work before writing the vertex buffer.
         * Queue the band clear after the upload and fence both with the draw. */
        gles_scissor(0, batch->view_scissor_bottom, batch->viewport_width,
                     batch->view_scissor_top - batch->view_scissor_bottom);
        gles_clear_color_float(0.0f, 0.0f, 0.0f, damage->opaque ? 1.0f : 0.0f);
        gles_clear(GL_COLOR_BUFFER_BIT);
    }
    if (clear_pixels) {
        struct state clear = {.solid = 1, .uniform = 1, .scissor = plan.bound};
        issue(&gl, batch, &clear, first_clear, clear_count, clear_pixels, height);
    } else if (clear_count) {
        /* A full vertex buffer leaves no space for the clear geometry. */
        gles_clear_color_float(0, 0, 0, 0);
        for (region = 0; region < clear_count; ++region) {
            const struct FM_Rect *r = &uncovered[region];
            gles_scissor(r->left, batch->view_top_first ? r->top : height - r->bottom,
                         r->right - r->left, r->bottom - r->top);
            gles_clear(GL_COLOR_BUFFER_BIT);
        }
    }
    int result = 0;
    if (planned && plan.chunks) {
        /* Plan again, issuing each chunk as it fills: the same parts land in
         * the same slots, which hold their uploaded copies. */
        plan.gl = &gl;
        plan.height = height;
        plan_frame(&plan, vectors);
        write_plan_vertices(batch, batch->quads + plan.slots);
        issue_plan(&gl, batch, height);
    } else if (planned) issue_plan(&gl, batch, height);
    else for (region = 0; region < plan.region_count; ++region) {
        /* The fallback must obey the same disjoint repaint regions as the
         * planned path; gaps still contain the previous straight image. */
        plan.bound = regions[region];
        batch->drawn_bound = plan.bound;
        result = issue_sequential(&gl, batch, &plan, width, height);
        if (batch->target) {
            do Focal_LayerGL_popTarget(batch); while (batch->target);
            setup_state(batch, width, height);
            reset_issued(&gl);
        }
        if (result < 0) break;
    }
    /* Only the last chunk's calls remain to describe what was painted. */
    batch->painted_known = planned && !plan.chunks && result >= 0;
    if (result < 0)
        discard_custom(batch, UINT32_MAX, &gl, width, height);
    else if (batch->custom_live | batch->custom_failed)
        retire_custom(&gl, batch, width, height);
    gles_disable(GL_SCISSOR_TEST);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    batch->draw_vectors = 0;
    return result;
}
int Focal_LayerGLDraw(struct Focal_LayerGL *batch, struct x70_glyphs *glyphs,
                      const struct x70_vector_atlases *vectors, int width, int height,
                      const struct FM_GLDamage *damage, int clear_band)
{
    struct Focal_LayerGLOcclusion occlusion;
    int draw_width = width, draw_height = height;
    xt20_crumb(9u, 0u);
    Focal_LayerGL_drawSize(batch, &draw_width, &draw_height);
    Focal_LayerGLOcclusion_init(&occlusion, batch, draw_width, draw_height);
    const int result = draw_frame(batch, glyphs, vectors, &occlusion, width, height, damage, 0, clear_band);
    xt20_crumb(9u, 1u);
    return result;
}

int Focal_LayerGLRepaint(struct Focal_LayerGL *batch, struct x70_glyphs *glyphs,
                          const struct x70_vector_atlases *vectors,
                          const struct Focal_LayerGLOcclusion *occlusion, int width, int height,
                          struct FM_GLDamage *damage)
{
    return draw_frame(batch, glyphs, vectors, occlusion, width, height, damage, damage, 0);
}

/* Add `r` to the disjoint list `rects`, which holds one more than the
 * result. A rectangle it overlaps merges into their bounding box; past
 * FM_GL_PAINTED_RECTS, the pair whose box adds the fewest pixels merges.
 * Once per frame over the frame's quads: built for size. */
#if defined(__clang__)
#define PAINTED_CODE __attribute__((noinline))
#else
#define PAINTED_CODE __attribute__((optimize("Os"), noinline))
#endif
static PAINTED_CODE void add_painted(struct FM_Rect *rects, unsigned int *count,
                                     struct FM_Rect r)
{
    unsigned int i, j, a = 0, b = 0;
    int added, least;
    for (;;) {
        for (i = 0; i < *count && !FM_Rect_overlaps(r, rects[i]); ++i) {}
        if (i == *count) {
            rects[(*count)++] = r;
            if (*count <= FM_GL_PAINTED_RECTS) return;
            for (least = INT32_MAX, i = 0; i < *count; ++i)
                for (j = i + 1; j < *count; ++j) {
                    added = (int)area(FM_Rect_join(rects[i], rects[j])) -
                        (int)area(rects[i]) - (int)area(rects[j]);
                    if (added < least) least = added, a = i, b = j;
                }
            i = a;
            r = rects[b];
            rects[b] = rects[--*count];
        }
        r = FM_Rect_join(r, rects[i]);
        rects[i] = rects[--*count];
    }
}

/* Each item of a draw call paints at most its quad under the call's scissor. */
PAINTED_CODE unsigned int Focal_LayerGL_painted(const struct Focal_LayerGL *batch, unsigned int tile,
                                   struct FM_Rect out[FM_GL_PAINTED_RECTS])
{
    struct FM_Rect rects[FM_GL_PAINTED_RECTS + 1];
    const int mask = (int)tile - 1;
    unsigned int count = 0, i, item;
    if (!batch->painted_known || batch->viewport_scale || batch->view_band_height)
        return FM_GL_PAINTED_RECTS + 1u;
    for (i = 0; i < batch->draw_count; ++i) {
        const struct Focal_LayerGLDraw *call = &batch->draws[i];
        const struct FM_Rect scissor = FM_Rect_fromBox(call->scissor);
        for (item = call->first; item != NO_ITEM; item = batch->items[item].next) {
            struct FM_Rect r = FM_Rect_intersect(
                quad_bounds(&batch->vertices[batch->items[item].quad * 4]), scissor);
            if (!FM_Rect_empty(r)) {
                r.left &= ~mask; r.top &= ~mask;
                r.right = (r.right + mask) & ~mask;
                r.bottom = (r.bottom + mask) & ~mask;
                add_painted(rects, &count, r);
            }
            if (item == call->last) break;
        }
    }
    for (i = 0; i < count; ++i) out[i] = rects[i];
    return count;
}

void Focal_LayerGL_releaseCustom(struct Focal_LayerGL *batch)
{
    discard_custom(batch, UINT32_MAX, 0, 0, 0);
}

void Focal_LayerGL_releaseGlyphs(struct Focal_LayerGL *batch)
{
    if (!batch || !batch->glyph_allocated) return;
    gles_delete_textures(X70_GLYPHS_PAGES, batch->textures + 1);
    gles_gen_textures(X70_GLYPHS_PAGES, batch->textures + 1);
    batch->glyph_allocated = batch->glyph_uploaded = 0;
}

void Focal_LayerGL_destroy(struct Focal_LayerGL *batch)
{
    unsigned int i;
    Focal_LayerGL_releaseCustom(batch);
    for (i = 0; i < 1 + X70_GLYPHS_PAGES; ++i)
        if (batch->textures[i]) break;
    if (i < 1 + X70_GLYPHS_PAGES)
        gles_delete_textures(1 + X70_GLYPHS_PAGES, batch->textures);
    for (i = 0; i < 1 + X70_GLYPHS_PAGES; ++i)
        batch->textures[i] = 0;
    batch->glyph_allocated = batch->glyph_uploaded = 0;
    gles_delete_buffers(2, batch->buffers);
    batch->buffers[0] = batch->buffers[1] = 0;
}
