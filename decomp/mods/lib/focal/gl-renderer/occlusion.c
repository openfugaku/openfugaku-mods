#include "focal_layer_gl_occlusion.h"

static int opaque_rectangle(const struct Focal_LayerGL *batch,
    const struct Focal_LayerGLSpan *span, unsigned int quad,
    int width, int height, struct FM_Rect *r)
{
    const struct Focal_LayerGLVertex *v = &batch->vertices[quad * 4];
    unsigned int i;
    int swap;
    if (span->texture || batch->atlas[FOCAL_LAYER_GL_ATLAS + 1] != 255 ||
        v[0].rgba[3] != 255) return 0;
    for (i = 0; i < 4; ++i)
        if (v[i].u != 1 || v[i].v != 1 ||
            v[0].rgba[0] != v[i].rgba[0] || v[0].rgba[1] != v[i].rgba[1] ||
            v[0].rgba[2] != v[i].rgba[2] || v[0].rgba[3] != v[i].rgba[3]) return 0;
    *r = (struct FM_Rect){v[0].x, v[0].y, v[2].x, v[2].y};
    if (r->right < r->left) { swap = r->left; r->left = r->right; r->right = swap; }
    if (r->bottom < r->top) { swap = r->top; r->top = r->bottom; r->bottom = swap; }
    *r = FM_Rect_intersect(FM_Rect_intersect(*r, FM_Rect_fromBox(span->clip)),
                           (struct FM_Rect){0, 0, width, height});
    return !FM_Rect_empty(*r);
}

static void add_cover(struct Focal_LayerGLOcclusion *occlusion,
                      const struct FM_Rect *bounds, unsigned int quad)
{
    unsigned int i = occlusion->count++;
    /* Keep covers ordered by quad, latest first. */
    while (i && occlusion->covers[i - 1u].quad < quad) {
        occlusion->covers[i] = occlusion->covers[i - 1u];
        --i;
    }
    occlusion->covers[i].bounds = *bounds;
    occlusion->covers[i].quad = quad;
}

void Focal_LayerGLOcclusion_init(struct Focal_LayerGLOcclusion *occlusion,
    const struct Focal_LayerGL *batch, int width, int height)
{
    unsigned int i;
    occlusion->count = 0;
    for (i = 0; i < batch->cover_count && i < FOCAL_LAYER_GL_LAYER_COVERS; ++i) {
        const struct Focal_LayerGLCover *cover = &batch->covers[i];
        const struct FM_Rect r = FM_Rect_intersect(FM_Rect_fromBox(cover->bounds),
                                                   (struct FM_Rect){0, 0, width, height});
        if (!FM_Rect_empty(r)) add_cover(occlusion, &r, cover->quad);
    }
    i = batch->span_count;
    while (i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[--i];
        unsigned int quad = span->first + span->count;
        if (span->texture) continue;
        while (quad > span->first) {
            struct FM_Rect r;
            --quad;
            if (!opaque_rectangle(batch, span, quad, width, height, &r)) continue;
            /* Covers cut what lies beneath them into more parts; thin rules
             * and small plates save too few pixels to pay for that. */
            if ((r.right - r.left) * (r.bottom - r.top) < width * height / 64) continue;
            add_cover(occlusion, &r, quad);
            if (occlusion->count == FOCAL_LAYER_GL_OCCLUDERS) return;
        }
    }
}

/* Whether one opaque solid tile alone covers `box`: a cover the occlusion
 * list left out because it was full. */
static int one_tile_covers(const struct Focal_LayerGL *batch, int width, int height,
                           const struct FM_Rect *box)
{
    unsigned int i = batch->span_count;
    while (i) {
        const struct Focal_LayerGLSpan *span = &batch->spans[--i];
        unsigned int quad = span->first + span->count;
        if (span->texture) continue;
        while (quad > span->first) {
            struct FM_Rect r;
            if (opaque_rectangle(batch, span, --quad, width, height, &r) &&
                FM_Rect_contains(r, *box)) return 1;
        }
    }
    return 0;
}

unsigned int Focal_LayerGL_uncoveredDamage(const struct Focal_LayerGLOcclusion *occlusion,
    const struct Focal_LayerGL *batch,
    int width, int height, const struct FM_GLDamage *damage,
    struct FM_Rect out[FM_GL_DAMAGE_RECTS])
{
    struct FM_Rect visible[FOCAL_LAYER_GL_VISIBLE_RECTS];
    const struct FM_Rect bounds = {damage->left, damage->top, damage->right, damage->bottom};
    const struct FM_Rect screen = {0, 0, width, height};
    unsigned int i, used = 0, count = damage->count ? damage->count : 1u;

    for (i = 0; i < count; ++i) {
        const struct FM_Rect box = FM_Rect_intersect(
            damage->count ? damage->rectangles[i] : bounds, screen);
        unsigned int pieces = Focal_LayerGL_visible(occlusion, 0, &box, visible);
        if (pieces == 1 && FM_Rect_equal(visible[0], box) &&
            one_tile_covers(batch, width, height, &box)) continue;
        if (used + pieces > FM_GL_DAMAGE_RECTS) {
            for (i = 0; i < count; ++i)
                out[i] = damage->count ? damage->rectangles[i] : bounds;
            return count;
        }
        for (unsigned int piece = 0; piece < pieces; ++piece)
            out[used++] = visible[piece];
    }
    return used;
}

unsigned int Focal_LayerGL_visible(const struct Focal_LayerGLOcclusion *occlusion,
    unsigned int after, const struct FM_Rect *bounds,
    struct FM_Rect out[FOCAL_LAYER_GL_VISIBLE_RECTS])
{
    const struct FM_Rect original = *bounds;
    struct FM_Rect spare[FOCAL_LAYER_GL_VISIBLE_RECTS];
    struct FM_Rect *pieces = out, *next = spare, *swap;
    unsigned int count = 1, cover, piece;
    if (FM_Rect_empty(original)) return 0;
    out[0] = original;
    for (cover = 0; cover < occlusion->count && count; ++cover) {
        const struct FM_Rect r = occlusion->covers[cover].bounds;
        if (occlusion->covers[cover].quad < after) break;
        if (!FM_Rect_overlaps(r, original)) continue;
        count = FM_Rects_subtract(next, FOCAL_LAYER_GL_VISIBLE_RECTS, pieces, count, r);
        if (count == FM_RECTS_FULL) {
            out[0] = original;
            return 1;
        }
        swap = pieces; pieces = next; next = swap;
    }
    if (pieces != out)
        for (piece = 0; piece < count; ++piece) out[piece] = pieces[piece];
    return count;
}

/* ---- The straight-alpha resolve list ------------------------------------
 * The backdrop holds premultiplied color: source-over with the paint
 * premultiplied by its alpha. The display converts a damaged pixel to
 * straight alpha when its alpha is neither 0 nor 255 and its RGB is not
 * zero; premultiplied black is straight black, and both ends of the alpha
 * range need nothing. A batch can prove which damaged pixels those are, so
 * the display converts only the list instead of every damaged pixel.
 *
 * An item leaves no colored translucent pixel when
 *   - its color is black: zero RGB tints alpha-atlas coverage (glyphs,
 *     shapes, solid paint), so every pixel it writes has zero RGB;
 *   - an opaque cover contains it: destination alpha 255 survives
 *     source-over whatever is blended above, and a later cover paints it
 *     over;
 *   - it is an opaque solid rectangle: alpha 255 over its whole box.
 * Every other item contributes its uncovered, damaged area as spans of one
 * 8-row band: the backdrop is stored in 8x8 tiles, so each piece is aligned
 * outward to tile edges, and vertically adjacent bands with equal spans
 * become one rectangle. The list is a fixed array; when it cannot take
 * another span, its two cheapest neighbours merge into their bounding box,
 * which frees a slot and only grows the converted area. */

struct resolve_list {
    struct FM_Rect rectangles[FM_GL_RESOLVE_RECTS];
    unsigned int count;
    int width, height;
};

static int resolve_overlaps(const struct FM_Rect *a, const struct FM_Rect *b)
{
    return a->left < b->right && b->left < a->right &&
           a->top < b->bottom && b->top < a->bottom;
}

static void resolve_union(struct FM_Rect *a, const struct FM_Rect *b)
{
    if (b->left < a->left) a->left = b->left;
    if (b->top < a->top) a->top = b->top;
    if (b->right > a->right) a->right = b->right;
    if (b->bottom > a->bottom) a->bottom = b->bottom;
}

/* Fold every rectangle `keep` now overlaps into it, so that no pixel is
 * listed twice and the resolve pass cannot convert it twice. */
static void resolve_absorb(struct resolve_list *list, unsigned int keep)
{
    unsigned int i = 0;
    while (i < list->count) {
        unsigned int last;
        if (i == keep) { ++i; continue; }
        if (!resolve_overlaps(&list->rectangles[keep], &list->rectangles[i])) { ++i; continue; }
        resolve_union(&list->rectangles[keep], &list->rectangles[i]);
        last = --list->count;
        if (last == keep) {
            list->rectangles[i] = list->rectangles[last];
            keep = i;
        } else if (last != i) list->rectangles[i] = list->rectangles[last];
        i = 0;
    }
}

static void resolve_join_bands(struct resolve_list *list);

/* Free one slot by merging the two neighbours whose bounding box adds the
 * least area, then fold in whatever that box now overlaps. */
static void resolve_merge_pair(struct resolve_list *list)
{
    unsigned int i, j, keep = 0, drop = 1;
    int least = -1;
    for (i = 0; i + 1 < list->count; ++i) {
        for (j = i + 1; j < list->count; ++j) {
            const struct FM_Rect *a = &list->rectangles[i];
            const struct FM_Rect *b = &list->rectangles[j];
            struct FM_Rect box = *a;
            int before, after;
            resolve_union(&box, b);
            before = (a->right - a->left) * (a->bottom - a->top) +
                     (b->right - b->left) * (b->bottom - b->top);
            after = (box.right - box.left) * (box.bottom - box.top);
            if (least < 0 || after - before < least) {
                least = after - before;
                keep = i;
                drop = j;
            }
        }
    }
    resolve_union(&list->rectangles[keep], &list->rectangles[drop]);
    --list->count;
    if (drop != list->count) list->rectangles[drop] = list->rectangles[list->count];
    resolve_absorb(list, keep);
}

/* Add one horizontal span of a single 8-row band, aligned outward to the
 * backdrop's tile columns. */
static void resolve_span(struct resolve_list *list, int left, int top, int right, int bottom)
{
    unsigned int i;
    left &= ~7;
    right = (right + 7) & ~7;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > list->width) right = list->width;
    if (bottom > list->height) bottom = list->height;
    if (right <= left || bottom <= top) return;
    for (i = 0; i < list->count; ++i) {
        struct FM_Rect *r = &list->rectangles[i];
        struct FM_Rect span;
        if (r->top != top || r->bottom != bottom) continue;
        if (right < r->left || left > r->right) continue;
        span = (struct FM_Rect){left, top, right, bottom};
        resolve_union(r, &span);
        resolve_absorb(list, i);
        return;
    }
    if (list->count >= FM_GL_RESOLVE_RECTS) {
        resolve_join_bands(list);
        if (list->count >= FM_GL_RESOLVE_RECTS) resolve_merge_pair(list);
        resolve_span(list, left, top, right, bottom);
        return;
    }
    list->rectangles[list->count] = (struct FM_Rect){left, top, right, bottom};
    ++list->count;
    /* A merged neighbour can span several bands; fold it in if it overlaps. */
    resolve_absorb(list, list->count - 1u);
}

/* Add a damaged piece as one span per 8-row band. */
static void resolve_piece(struct resolve_list *list, int left, int top, int right, int bottom)
{
    int band;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > list->width) right = list->width;
    if (bottom > list->height) bottom = list->height;
    if (right <= left || bottom <= top) return;
    for (band = top & ~7; band < bottom; band += 8) {
        int last = band + 8;
        if (last > list->height) last = list->height;
        resolve_span(list, left, band, right, last);
    }
}

/* Join vertically adjacent bands whose spans are equal. */
static void resolve_join_bands(struct resolve_list *list)
{
    unsigned int i, j;
    int joined;
    do {
        joined = 0;
        for (i = 0; i < list->count && !joined; ++i) {
            for (j = i + 1; j < list->count; ++j) {
                struct FM_Rect *a = &list->rectangles[i];
                struct FM_Rect *b = &list->rectangles[j];
                if (a->left != b->left || a->right != b->right) continue;
                if (a->bottom != b->top && b->bottom != a->top) continue;
                resolve_union(a, b);
                --list->count;
                if (j != list->count) list->rectangles[j] = list->rectangles[list->count];
                joined = 1;
                break;
            }
        }
    } while (joined);
}

/* Whether a quad's paint contributes no color: an alpha atlas sampled with
 * zero RGB writes premultiplied black, which is straight black. RGBA pages
 * (artwork and images) always contribute their own color. */
static int resolve_black(const struct Focal_LayerGLVertex *v, unsigned int texture)
{
    unsigned int i;
    if (texture >= FOCAL_LAYER_GL_VECTOR_TEXTURE) return 0;
    for (i = 0; i < 4; ++i)
        if (v[i].rgba[0] || v[i].rgba[1] || v[i].rgba[2]) return 0;
    return 1;
}

/* One damage rectangle, or the damage's bounding rectangle. */
static struct FM_Rect resolve_damage_rectangle(const struct FM_GLDamage *damage,
                                                     unsigned int index)
{
    struct FM_Rect bounds = {
        damage->left, damage->top, damage->right, damage->bottom};
    return damage->count ? damage->rectangles[index] : bounds;
}

/* Add a box's intersection with every damage rectangle. */
static void resolve_damaged_area(struct resolve_list *list, const struct FM_Rect *box,
                                 const struct FM_GLDamage *damage)
{
    const unsigned int count = damage->count ? damage->count : 1u;
    unsigned int i;
    for (i = 0; i < count; ++i) {
        const struct FM_Rect r = resolve_damage_rectangle(damage, i);
        const int left = box->left > r.left ? box->left : r.left;
        const int top = box->top > r.top ? box->top : r.top;
        const int right = box->right < r.right ? box->right : r.right;
        const int bottom = box->bottom < r.bottom ? box->bottom : r.bottom;
        if (right > left && bottom > top) resolve_piece(list, left, top, right, bottom);
    }
}

/* Add a box's damaged pixels that no opaque cover hides. Any opaque cover
 * sends its pixels to alpha 255: the cover either paints them over or hides
 * them, and source-over keeps a destination alpha of 255. */
static void resolve_covered_area(struct resolve_list *list,
                                 const struct Focal_LayerGLOcclusion *occlusion,
                                 const struct FM_Rect *box,
                                 const struct FM_GLDamage *damage,
                                 struct FM_Rect *visible)
{
    unsigned int cover, i, pieces;
    for (cover = 0; cover < occlusion->count; ++cover)
        if (resolve_overlaps(box, &occlusion->covers[cover].bounds)) break;
    if (cover == occlusion->count) {
        resolve_damaged_area(list, box, damage);
        return;
    }
    pieces = Focal_LayerGL_visible(occlusion, 0, box, visible);
    for (i = 0; i < pieces; ++i) resolve_damaged_area(list, &visible[i], damage);
}

/* Weak: builds without the image drawer (web, probes, tests) have none. */
extern int Focal_LayerGL_imageDrawerId(void) __attribute__((weak));

/* The pixels an image-drawer item can paint: its box grown by a pixel, within
 * its scissor. A split filter (the edge effect) cuts the quad into pieces of
 * its own: then only the scissor bounds them. 0 for any other drawer. */
static int resolve_image_box(const struct Focal_LayerGL *batch,
                             const struct Focal_LayerGLSpan *span, int width, int height,
                             struct FM_Rect *box)
{
    const int drawer = &Focal_LayerGL_imageDrawerId ? Focal_LayerGL_imageDrawerId() : 0;
    const struct Focal_LayerGLCustomFrame *frame;
    int x0, y0, x1, y1;
    if (drawer <= 0 || span->first >= batch->custom_count ||
        batch->custom[span->first].id != (unsigned int)drawer) return 0;
    frame = &batch->custom[span->first].frame;
    x0 = frame->scissor[0];
    y0 = frame->scissor[1];
    x1 = frame->scissor[2];
    y1 = frame->scissor[3];
    if (!frame->split_filter) {
        if (x0 < frame->box[0] - 1) x0 = frame->box[0] - 1;
        if (y0 < frame->box[1] - 1) y0 = frame->box[1] - 1;
        if (x1 > frame->box[2] + 1) x1 = frame->box[2] + 1;
        if (y1 > frame->box[3] + 1) y1 = frame->box[3] + 1;
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > width) x1 = width;
    if (y1 > height) y1 = height;
    *box = (struct FM_Rect){x0, y0, x1 > x0 ? x1 : x0, y1 > y0 ? y1 : y0};
    return 1;
}

/* Classify every item of the batch. 0 when an item kind is unknown. */
static int resolve_batch(struct resolve_list *list,
                         const struct Focal_LayerGLOcclusion *occlusion,
                         const struct Focal_LayerGL *batch,
                         int width, int height, const struct FM_GLDamage *damage)
{
    struct FM_Rect visible[FOCAL_LAYER_GL_VISIBLE_RECTS];
    const struct FM_Rect bounds = {
        damage->left, damage->top, damage->right, damage->bottom};
    unsigned int span_index;
    for (span_index = 0; span_index < batch->span_count; ++span_index) {
        const struct Focal_LayerGLSpan *span = &batch->spans[span_index];
        const unsigned int end = (unsigned int)span->first + span->count;
        unsigned int quad;
        if (span->texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) {
            struct FM_Rect box;
            /* A custom drawer paints with its own GL state: nothing is known,
             * except for the image drawer, which paints one quad inside its
             * box (fitted pictures round outward by at most a pixel). */
            if (!resolve_image_box(batch, span, width, height, &box)) return 0;
            resolve_covered_area(list, occlusion, &box, damage, visible);
            continue;
        }
        for (quad = span->first; quad < end; ++quad) {
            const struct Focal_LayerGLVertex *v = &batch->vertices[quad * 4];
            struct FM_Rect box, opaque;
            unsigned int i;
            int x0 = v[0].x, x1 = v[0].x, y0 = v[0].y, y1 = v[0].y;
            for (i = 1; i < 4; ++i) {
                if (v[i].x < x0) x0 = v[i].x;
                if (v[i].x > x1) x1 = v[i].x;
                if (v[i].y < y0) y0 = v[i].y;
                if (v[i].y > y1) y1 = v[i].y;
            }
            if (x0 < span->clip[0]) x0 = span->clip[0];
            if (y0 < span->clip[1]) y0 = span->clip[1];
            if (x1 > span->clip[2]) x1 = span->clip[2];
            if (y1 > span->clip[3]) y1 = span->clip[3];
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > width) x1 = width;
            if (y1 > height) y1 = height;
            box = (struct FM_Rect){x0, y0, x1, y1};
            if (!resolve_overlaps(&box, &bounds)) continue;
            /* A pixel-aligned opaque solid rectangle is itself opaque. */
            if (opaque_rectangle(batch, span, quad, width, height, &opaque)) continue;
            if (resolve_black(v, span->texture)) continue;
            resolve_covered_area(list, occlusion, &box, damage, visible);
        }
    }
    return 1;
}

int Focal_LayerGL_resolveDamageWith(const struct Focal_LayerGLOcclusion *occlusion,
                                    const struct Focal_LayerGL *batch, int width, int height,
                                    struct FM_GLDamage *damage)
{
    struct resolve_list list;
    unsigned int i;
    damage->resolve_known = 0;
    damage->resolve_count = 0;
    if (!occlusion || !batch || !damage || !width || !height || damage->opaque) return 0;
    list.count = 0;
    list.width = width;
    list.height = height;
    if (!resolve_batch(&list, occlusion, batch, width, height, damage)) return 0;
    resolve_join_bands(&list);
    for (i = 0; i < list.count; ++i) damage->resolve[i] = list.rectangles[i];
    damage->resolve_count = list.count;
    damage->resolve_known = 1;
    return 1;
}

int Focal_LayerGL_resolveDamage(const struct Focal_LayerGL *batch, int width, int height,
                                struct FM_GLDamage *damage)
{
    struct Focal_LayerGLOcclusion occlusion;
    if (!batch || !damage || !width || !height || damage->opaque) {
        if (damage) { damage->resolve_known = 0; damage->resolve_count = 0; }
        return 0;
    }
    Focal_LayerGLOcclusion_init(&occlusion, batch, width, height);
    return Focal_LayerGL_resolveDamageWith(&occlusion, batch, width, height, damage);
}

int Focal_LayerGL_coversDamageWith(const struct Focal_LayerGLOcclusion *occlusion,
                                   const struct Focal_LayerGL *batch, int width, int height,
                                   const struct FM_GLDamage *damage)
{
    /* A sliding page and its stationary rail can cover a rectangle together. */
    struct FM_Rect visible[FOCAL_LAYER_GL_VISIBLE_RECTS];
    unsigned int i, count = damage->count ? damage->count : 1u;
    for (i = 0; i < count; ++i) {
        struct FM_Rect box = {damage->left, damage->top, damage->right, damage->bottom};
        if (damage->count) box = damage->rectangles[i];
        box = FM_Rect_intersect(box, (struct FM_Rect){0, 0, width, height});
        if (Focal_LayerGL_visible(occlusion, 0, &box, visible) &&
            !one_tile_covers(batch, width, height, &box)) return 0;
    }
    return 1;
}

int Focal_LayerGL_coversDamage(const struct Focal_LayerGL *batch, int width, int height,
                               const struct FM_GLDamage *damage)
{
    struct Focal_LayerGLOcclusion occlusion;
    Focal_LayerGLOcclusion_init(&occlusion, batch, width, height);
    return Focal_LayerGL_coversDamageWith(&occlusion, batch, width, height, damage);
}
