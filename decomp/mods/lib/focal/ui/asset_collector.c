#include "focal_assets.h"
#include "focal_layer_layout.h"

#include <stdint.h>
#include <string.h>

/* Add the vector once: its ID, height, width and paint set are its atlas
 * key. */
static int append_vector(struct Focal_VectorAsset *items, unsigned int *count,
                         unsigned int capacity, unsigned int id,
                         unsigned int size, unsigned int width,
                         unsigned int paint_set)
{
    unsigned int i;
    for (i = 0; i < *count; ++i)
        if (items[i].id == id && items[i].size == size && items[i].width == width &&
            items[i].paint_set == paint_set)
            return 0;
    if (*count >= capacity) return -1;
    items[*count] = (struct Focal_VectorAsset){id, size, (unsigned char)paint_set,
                                               (unsigned short)width};
    ++*count;
    return 0;
}

static unsigned int glyph_slot(unsigned int code, unsigned int size)
{
    return (code * 2654435761u ^ size * 2246822519u) &
        (X70_GLYPHS_MAX * 2u - 1u);
}

/* Find the glyph's slot, or the empty slot where it belongs. */
static unsigned int find_glyph_slot(const struct Focal_Collector *collector,
                                    unsigned int code, unsigned int size)
{
    unsigned int slot = glyph_slot(code, size);
    const struct Focal_LayoutAssets *assets = collector->assets;
    while (collector->glyph_slots[slot]) {
        const struct Focal_Asset *asset =
            &assets->glyphs[collector->glyph_slots[slot] - 1u];
        if (asset->id == code && asset->size == size) break;
        slot = (slot + 1u) & (X70_GLYPHS_MAX * 2u - 1u);
    }
    return slot;
}

/* Note a glyph a layout uses; `present` says whether the atlas has it. */
static void collect_glyph(struct Focal_Collector *collector, unsigned int code,
                          unsigned int size, int present)
{
    struct Focal_LayoutAssets *assets = collector->assets;
    if (!present) {
        ++collector->missing;
        if (collector->wants) (void)x70_glyph_wants_add(collector->wants, code, size);
    }
    if (!assets) return;
    unsigned int slot = find_glyph_slot(collector, code, size);
    if (collector->glyph_slots[slot]) return;
    if (assets->glyph_count == X70_GLYPHS_MAX) {
        collector->overflow = 1;
        return;
    }
    assets->glyphs[assets->glyph_count++] = (struct Focal_Asset){code, size};
    collector->glyph_slots[slot] = (unsigned short)assets->glyph_count;
}

/* The atlas, when readable now: the rasterizing task may be mid-insert. */
static struct x70_glyphs *read_atlas(struct Focal_Collector *collector)
{
    return collector->glyphs && x70_glyphs_read_begin(collector->glyphs) ?
        collector->glyphs : 0;
}

static int collector_round(float v)
{
    return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

static unsigned int collector_scale_size(const struct Focal_Collector *c, unsigned int size, int *scaled)
{
    if (c->scale_x > 0.0f && c->scale_y > 0.0f && (c->scale_x != 1.0f || c->scale_y != 1.0f)) {
        unsigned int lh = X70_GLYPH_HEIGHT(size), lw = X70_GLYPH_WIDTH(size);
        int sh = collector_round((float)lh * c->scale_y);
        int sw = collector_round((float)lw * c->scale_x);
        if (sh < 1) sh = 1;
        if (sh > 99) sh = 99;
        if (sw < 1) sw = 1;
        if (sw > sh) sw = sh;
        if (scaled) *scaled = 1;
        return X70_GLYPH_SIZE((unsigned int)sh, (unsigned int)sw);
    }
    if (scaled) *scaled = 0;
    return size;
}

static void collect_text(struct Focal_Collector *collector, const char *cursor,
                         const char *end, unsigned int size)
{
    struct x70_glyphs *glyphs = read_atlas(collector);
    size = x70_glyphs_atlas_size(collector_scale_size(collector, size, 0));
    while (cursor < end) {
        unsigned int code = x70_utf8_next(&cursor, end);
        collect_glyph(collector, code, size,
                      glyphs && x70_glyphs_find(glyphs, code, size));
    }
    if (glyphs) x70_glyphs_read_end(glyphs);
}

Clay_Dimensions Focal_Collector_measureText(Clay_StringSlice text,
                                             Clay_TextElementConfig *config,
                                             void *opaque)
{
    struct Focal_Collector *collector = opaque;
    const char *cursor = text.chars;
    const char *end = cursor + (text.length > 0 ? text.length : 0);
    struct x70_glyphs *glyphs = read_atlas(collector);
    int scaled = 0;
    unsigned int size = collector_scale_size(collector,
                                             x70_glyphs_font_size(config->fontId, config->fontSize),
                                             &scaled);
    unsigned int atlas_size = x70_glyphs_atlas_size(size);
    int letter_spacing = scaled ? collector_round((float)config->letterSpacing * collector->scale_x)
                                : config->letterSpacing;
    int font_tracking = collector->glyphs ? collector->glyphs->tracking : 0;
    letter_spacing *= X70_GLYPH_SUBPIXEL;
    const int tracking = font_tracking * X70_GLYPH_SUBPIXEL + letter_spacing;
    int width = 0;
    while (cursor < end) {
        unsigned int code = x70_utf8_next(&cursor, end);
        const struct x70_glyph *glyph = glyphs ? x70_glyphs_find(glyphs, code, atlas_size) : 0;
        collect_glyph(collector, code, atlas_size, glyph != 0);
        /* A missing glyph's estimate lasts until its metrics arrive. */
        if (glyph) {
            width += scaled || atlas_size != size ? FM_Glyph_scaledAdvance(glyph, size, tracking)
                                                  : x70_glyphs_advance(glyphs, glyph, letter_spacing);
        } else {
            unsigned int orig_h = X70_GLYPH_HEIGHT(size);
            const struct x70_glyph *original = glyphs && X70_GLYPH_WIDTH(size) != orig_h
                ? x70_glyphs_find(glyphs, code, orig_h) : 0;
            width += original ? FM_Glyph_scaledAdvance(original, size, tracking)
                              : FM_Glyph_estimatedAdvance(size, tracking);
        }
    }
    if (glyphs) x70_glyphs_read_end(glyphs);
    const float pixels = (float)width / X70_GLYPH_SUBPIXEL;
    return (Clay_Dimensions){scaled ? pixels / collector->scale_x : pixels, (float)config->fontSize};
}

/* The atlas holds the glyph at the viewport's pixels; its bounds are answered in layout units, as
 * measureText answers a width. */
int Focal_Collector_glyphBounds(struct Focal_Collector *collector, unsigned int code,
                                unsigned int size, int *left, unsigned int *width)
{
    struct x70_glyphs *glyphs = read_atlas(collector);
    int scaled = 0, ink_left = 0;
    unsigned int ink_width = 0;
    size = x70_glyphs_atlas_size(collector_scale_size(collector, size, &scaled));
    /* A glyph still to come counts as an estimate, so what is laid out without its bounds is laid
     * out again when it arrives: its text's width alone may come from Clay's cache. */
    collect_glyph(collector, code, size, glyphs && x70_glyphs_find(glyphs, code, size));
    if (glyphs) x70_glyphs_read_end(glyphs);
    if (!x70_glyphs_ink_bounds(collector->glyphs, code, size, &ink_left, &ink_width)) return 0;
    if (!scaled) {
        *left = ink_left;
        *width = ink_width;
        return 1;
    }
    *left = collector_round((float)ink_left / collector->scale_x);
    *width = (unsigned int)collector_round((float)ink_width / collector->scale_x);
    return 1;
}

int Focal_Collector_estimated(void *opaque)
{
    const struct Focal_Collector *collector = opaque;
    return collector->missing;
}

void Focal_Collector_begin(struct Focal_Collector *collector,
                           struct x70_glyphs *glyphs,
                           struct Focal_LayoutAssets *assets,
                           struct x70_glyph_wants *wants)
{
    unsigned int i;
    memset(collector, 0, sizeof *collector);
    collector->glyphs = glyphs;
    collector->assets = assets;
    collector->wants = wants;
    if (!assets) return;
    /* Index the glyphs already collected, so they are not added again. */
    for (i = 0; i < assets->glyph_count; ++i) {
        unsigned int slot = find_glyph_slot(collector, assets->glyphs[i].id,
                                            assets->glyphs[i].size);
        if (!collector->glyph_slots[slot])
            collector->glyph_slots[slot] = (unsigned short)(i + 1u);
    }
}

void Focal_Collector_measure(struct Focal_Collector *collector)
{
    Clay_SetMeasureTextFunction(Focal_Collector_measureText, collector);
}

void Focal_Collector_commands(struct Focal_Collector *collector,
                              Clay_RenderCommandArray commands)
{
    struct Focal_LayoutAssets *assets = collector->assets;
    int i;
    for (i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        unsigned int id, height, width;
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_TEXT) {
            const Clay_TextRenderData *text = &command->renderData.text;
            /* Cached measurements bypass collect_measure. Enumerate their
             * rendered text too, keeping discovery independent of cache hits. */
            collect_text(collector, text->stringContents.chars,
                         text->stringContents.chars + text->stringContents.length,
                         x70_glyphs_font_size(text->fontId, text->fontSize));
        }
        if (command->commandType != CLAY_RENDER_COMMAND_TYPE_IMAGE) continue;
        id = (unsigned int)(uintptr_t)command->renderData.image.imageData;
        height = command->boundingBox.height > 0 ?
            (unsigned int)(command->boundingBox.height + 0.5f) : 0;
        width = command->boundingBox.width > 0 ?
            (unsigned int)(command->boundingBox.width + 0.5f) : 0;
        if (id && height && append_vector(assets->vectors,
                &assets->vector_count, X70_VECTORS_MAX, id, height, width,
                (unsigned int)(uintptr_t)command->userData))
            collector->overflow = 1;
    }
}

void Focal_Collector_item(const struct Focal_DLItem *item, const char *text,
                          void *opaque)
{
    struct Focal_Collector *collector = opaque;
    struct Focal_LayoutAssets *assets = collector->assets;
    if (FOCAL_DL_OP(item) == FOCAL_DL_TEXT) {
        collect_text(collector, text, text + FOCAL_DL_TEXT_LENGTH(item->arg),
                     x70_glyphs_font_size(item->a, item->b));
        return;
    }
    if (assets && FOCAL_DL_OP(item) == FOCAL_DL_IMAGE && item->arg && item->h > 0 &&
        append_vector(assets->vectors, &assets->vector_count, X70_VECTORS_MAX,
                      item->arg, (unsigned int)(item->h + FOCAL_DL_SUBPIXEL / 2) /
                                     FOCAL_DL_SUBPIXEL,
                      item->w > 0 ? (unsigned int)(item->w + FOCAL_DL_SUBPIXEL / 2) /
                                        FOCAL_DL_SUBPIXEL : 0,
                      item->a))
        collector->overflow = 1;
}

int Focal_Collector_end(struct Focal_Collector *collector)
{
    /* Keep actual metrics between revisions; estimates must never survive
     * the font job that replaces them. */
    Clay_SetMeasureTextFunction(Focal_LayerLayout_measureGlyphs,
                                (void *)collector->glyphs);
    if (collector->missing) Clay_ResetMeasureTextCache();
    return collector->overflow ? -1 : 0;
}
