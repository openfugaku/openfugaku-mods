#include "x70mod.h"
#include "api.h"
#include "x70_spare_memory.h"
#include "x70_glyphs.h"
#include "fm_glyph_coverage.h"
#include "ui/render/ov48b_state.h"
#include "graphics/fonts/font_objects.h"

#include <limits.h>


X70_SHARED static unsigned char *glyph_scratch;
/* Focal's arena part (x70_glyphs_setScratch), kept for every request; a body
 * without one borrows the planned scratch for each request. */
X70_SHARED static unsigned char *lent_scratch;
static struct RasterContext {
    struct ov48b_text_configuration saved;
    struct ov48b_text_configuration glyph;
    unsigned short rtl_advances[0x70u];
    unsigned int active_handle;
} raster_state;

void x70_glyphs_setScratch(unsigned char *scratch)
{
    lent_scratch = glyph_scratch = scratch;
}

static void return_scratch(void)
{
    if (glyph_scratch != lent_scratch)
        x70_spare_memory_release(glyph_scratch);
    glyph_scratch = lent_scratch;
}
X70_SHARED volatile unsigned int FM_StockGlyphs_debug_stage;
X70_SHARED volatile unsigned int FM_StockGlyphs_debug_state[8];

static int read_option(int key, unsigned int *value)
{
    int option = overlay_font_object_get_option(
        (struct obj_019a *)ov48b_font_engine.handle, key);
    if (option < 0) return -1;
    *value = (unsigned int)option;
    return 0;
}

int x70_glyphs_capture_configuration(struct ov48b_text_configuration *configuration)
{
    unsigned int enabled, advance, background_style, option, i;
    unsigned char *colors = (unsigned char *)configuration->colors;

    if (!ov48b_font_engine.handle) return -1;
    *configuration = (struct ov48b_text_configuration){0};
    if (read_option(1, &configuration->width) ||
        read_option(2, &configuration->height) || read_option(4, &option)) return -1;
    configuration->italic = (int)option;
    if (read_option(5, &option)) return -1;
    configuration->underline = (int)option;
    if (read_option(23, &configuration->underline_position) ||
        read_option(24, &configuration->underline_width) || read_option(47, &option)) return -1;
    configuration->format = (int)option;
    if (read_option(20, &enabled) || read_option(21, &advance) ||
        read_option(3, &background_style)) return -1;

    if (enabled == 0) {
        configuration->mode = 0;
        configuration->background_style = background_style;
        for (i = 0; i < 4; ++i) {
            colors[i] = ov48b_font_engine.foreground[i];
            colors[4 + i] = ov48b_font_engine.background[i];
        }
    } else if (enabled == 1) {
        configuration->mode = 1;
        configuration->advance = advance;
        for (i = 0; i < 4; ++i) {
            colors[i] = ov48b_font_engine.edge[i];
            colors[4 + i] = ov48b_font_engine.background[i];
            colors[8 + i] = ov48b_font_engine.foreground[i];
        }
    } else {
        return -1;
    }
    return 0;
}

int x70_glyphs_restore_configuration(const struct ov48b_text_configuration *configuration)
{
    return ov48b_configure_font(configuration) ? 0 : -1;
}

static int stock_advance(const unsigned short *text, unsigned int size,
                         struct ov48b_text_metrics *metrics)
{
    int measured = ov48b_get_text_metrics(text, metrics);

    if (measured && metrics->width <= UCHAR_MAX) return 0;
    /* RTL layout metrics can report the whole line extent. Hebrew text
     * shaping advances spacing characters by the requested cell size and
     * keeps combining marks at the current pen position. */
    metrics->width = FM_GlyphCoverage_hasHebrewAdvance(text[0]) ? size : 0;
    return 0;
}

static void glyph_configuration(struct ov48b_text_configuration *configuration,
                                unsigned int size)
{
    *configuration = (struct ov48b_text_configuration){0};
    /* Stock condenses a resource's text by its cell width (ov48b_prepare_text). */
    configuration->width = X70_GLYPH_WIDTH(size);
    configuration->height = X70_GLYPH_HEIGHT(size);
    configuration->mode = 0;
    configuration->advance = 0;
    configuration->colors[0] = 0xffffffffu;
    configuration->colors[1] = 0xff000000u;
    configuration->format = 2;
}

static unsigned int space_advance(void)
{
    unsigned short text[2] = {'n', 0};
    struct ov48b_text_metrics metrics = {0};

    if (!ov48b_get_text_metrics(text, &metrics)) return 0;
    return metrics.width / 2u;
}

/* RTL fonts can return a line-sized bitmap with one glyph positioned in it.
 * Measure the stock advance first, then crop only its coverage while retaining
 * the glyph's offset inside that line. */
static int rasterize_wide_layout(struct x70_glyph_bitmap *cell,
                                 const unsigned short *text, unsigned int units,
                                 unsigned int stock_advance,
                                 const struct ov48b_text_configuration *saved,
                                 const struct ov48b_text_configuration *glyph)
{
    struct obj_019a *handle = (struct obj_019a *)ov48b_font_engine.handle;
    struct ov48b_text_metrics metrics = {0};
    struct ov48b_text_configuration layout = *glyph;
    struct list2_019a *bitmap = 0;
    unsigned int width, height, stride, left, top, ink_width, ink_height;
    int result = -1;

    if (x70_glyphs_restore_configuration(saved)) {
        FM_StockGlyphs_debug_stage = 31;
        goto done;
    }
    if (stock_advance == UINT_MAX) {
        if (!ov48b_get_text_metrics(text, &metrics)) {
            FM_StockGlyphs_debug_stage = 32;
            goto done;
        }
        stock_advance = metrics.width;
    }
    FM_StockGlyphs_debug_state[0] = stock_advance;
    if (stock_advance > UCHAR_MAX) {
        FM_StockGlyphs_debug_stage = 33;
        goto done;
    }

    layout.width = saved->width;
    layout.height = saved->height;
    if (!ov48b_configure_font(&layout)) {
        FM_StockGlyphs_debug_stage = 34;
        goto done;
    }
    if (overlay_font_prepare_bitmap(handle, text, (int)units, 1,
                                    &bitmap, 0, 0, 0, 0, 0) < 0 || !bitmap) {
        FM_StockGlyphs_debug_stage = 35;
        goto done;
    }
    width = (unsigned int)bitmap->width_10;
    height = (unsigned int)bitmap->height_14;
    FM_StockGlyphs_debug_state[2] = width;
    FM_StockGlyphs_debug_state[3] = height;
    FM_StockGlyphs_debug_state[4] = (unsigned int)bitmap->stride_18;
    FM_StockGlyphs_debug_state[5] = (unsigned int)bitmap->format_1c;
    if (width > 1024u || height > 512u ||
        (height && width > 262144u / height) || bitmap->format_1c != 8 ||
        bitmap->stride_18 < (int)width) {
        FM_StockGlyphs_debug_stage = 36;
        goto done;
    }
    if (!width || !height) {
        cell->advance = stock_advance * X70_GLYPH_SUBPIXEL;
        result = 0;
        goto done;
    }
    if (overlay_font_prepare_bitmap(handle, text, (int)units, 2,
                                    &bitmap, 0, 0, 0, 0, 0) < 0 ||
        !bitmap->buffer_24) {
        FM_StockGlyphs_debug_stage = 37;
        goto done;
    }
    stride = (unsigned int)bitmap->stride_18;
    if (FM_GlyphCoverage_inkBounds(bitmap->buffer_24, width, height, stride,
                        &left, &top, &ink_width, &ink_height) ||
        !ink_width || !ink_height ||
        ink_width > X70_GLYPHS_PAGE - 2u ||
        ink_height > X70_GLYPHS_PAGE - 2u ||
        ink_width * ink_height > X70_GLYPHS_SCRATCH_BYTES ||
        left > SCHAR_MAX || top > SCHAR_MAX ||
        left + ink_width > width || top + ink_height > height) {
        FM_StockGlyphs_debug_stage = 38;
        goto done;
    }
    FM_StockGlyphs_debug_state[6] = (left << 24) | (top << 16) |
        (ink_width << 8) | ink_height;
    if (FM_GlyphCoverage_copyAlpha(bitmap->buffer_24 + top * stride + left,
                   glyph_scratch, ink_width, ink_height, stride)) {
        FM_StockGlyphs_debug_stage = 39;
        goto done;
    }
    cell->width = ink_width;
    cell->height = ink_height;
    cell->left = (int)left;
    cell->top = (int)top;
    cell->advance = stock_advance * X70_GLYPH_SUBPIXEL;
    cell->alpha = glyph_scratch;
    result = 0;
    FM_StockGlyphs_debug_state[7] = (unsigned int)result;
    FM_StockGlyphs_debug_stage = result ? 41 : 40;

done:
    if (bitmap && overlay_font_prepare_bitmap(handle, text, (int)units, 4,
                                              &bitmap, 0, 0, 0, 0, 0) < 0)
    {
        FM_StockGlyphs_debug_stage = 90;
        result = -1;
    }
    if (!ov48b_configure_font(glyph)) {
        FM_StockGlyphs_debug_stage = 91;
        result = -1;
    }
    return result;
}

static int rasterize_codepoint(struct x70_glyph_bitmap *cell, unsigned int code,
                               unsigned int size,
                               unsigned int stock_advance,
                               const struct ov48b_text_configuration *saved,
                               const struct ov48b_text_configuration *glyph)
{
    unsigned short text[3];
    struct obj_019a *handle = (struct obj_019a *)ov48b_font_engine.handle;
    struct list2_019a *bitmap = 0;
    unsigned int units, width, height;
    int result = -1, wide_layout = 0;

    /* A failed measurement is retried later; a zero advance would be cached
     * and join every word for the rest of the session. */
    if (code <= 0x20u) {
        cell->advance = space_advance() * X70_GLYPH_SUBPIXEL;
        return cell->advance ? 0 : -1;
    }

    /* The active Latin-5 handle dispatches PUA glyphs to its FONT_ICON base context. */
    if (code <= 0xffffu) {
        text[0] = (unsigned short)code;
        units = 1;
    } else {
        unsigned int value = code - 0x10000u;
        text[0] = (unsigned short)(0xd800u + (value >> 10));
        text[1] = (unsigned short)(0xdc00u + (value & 0x3ffu));
        units = 2;
    }
    text[units] = 0;

    /* RTL font layouts can span a full line when configured as a square
     * glyph. Restore the stock dimensions before asking the engine to lay out
     * Hebrew so its advance and bitmap retain the font's natural direction. */
    if (code >= 0x0590u && code <= 0x05ffu)
        return rasterize_wide_layout(cell, text, units, stock_advance,
                                     saved, glyph);

    /* Measure once, then render the engine's padded coverage bitmap. Stock's
     * RGBA wrapper measures twice more and expands this same bitmap. */
    if (overlay_font_prepare_bitmap(handle, text, (int)units, 1,
                                    &bitmap, 0, 0, 0, 0, 0) < 0 || !bitmap) {
        wide_layout = 1;
        goto done;
    }
    width = (unsigned int)bitmap->width_10;
    height = (unsigned int)bitmap->height_14;
    if (width > 100u || height > 100u ||
        width * height > X70_GLYPHS_SCRATCH_BYTES ||
        bitmap->format_1c != 8 || bitmap->stride_18 < (int)width) {
        wide_layout = 1;
        goto done;
    }
    /* Empty coverage still needs the stock advance, measured independently
     * of the bitmap dimensions by the wide-layout path. */
    if (!width || !height) {
        wide_layout = 1;
        goto done;
    }
    if (overlay_font_prepare_bitmap(handle, text, (int)units, 2,
                                    &bitmap, 0, 0, 0, 0, 0) < 0 ||
        !bitmap->buffer_24) {
        wide_layout = 1;
        goto done;
    }
    if (FM_GlyphCoverage_copyAlpha(bitmap->buffer_24, glyph_scratch,
                    width, height, (unsigned int)bitmap->stride_18)) goto done;
    cell->width = width;
    cell->height = height;
    cell->advance = width * X70_GLYPH_SUBPIXEL;
    cell->alpha = glyph_scratch;
    result = 0;
done:
    if (overlay_font_prepare_bitmap(handle, text, (int)units, 4,
                                    &bitmap, 0, 0, 0, 0, 0) < 0)
        return -1;
    if (wide_layout)
        return rasterize_wide_layout(cell, text, units, UINT_MAX,
                                     saved, glyph);
    return result;
}

static int begin_raster(const char *utf8, unsigned int length, unsigned int size,
                     void **context)
{
    const char *cursor = utf8;
    const char *end = utf8 + length;
    struct RasterContext *state;
    unsigned int code, i;

    if (ov48b_font_engine.language < 0 || ov48b_font_engine.language > 6) {
        FM_StockGlyphs_debug_stage = 100;
        return -1;
    }
    if (!glyph_scratch) {
        FM_MEMORY_PLAN(scratch, "glyphs-x70/scratch", FM_PLAN_REQUIRED, FM_PLAN_ALL_PHASES, "",
                       FM_PLAN_DEVICE, X70_GLYPHS_SCRATCH_BYTES, 4, 1);
        glyph_scratch = FM_PLAN_RESERVE(scratch, X70_GLYPHS_SCRATCH_BYTES);
    }
    if (!glyph_scratch) {
        FM_StockGlyphs_debug_stage = 101;
        return -1;
    }

    state = &raster_state;
    state->active_handle = (unsigned int)ov48b_font_engine.handle;
    if (x70_glyphs_capture_configuration(&state->saved)) {
        FM_StockGlyphs_debug_stage = 102;
        goto release_scratch;
    }
    for (i = 0; i < 0x70u; ++i) state->rtl_advances[i] = USHRT_MAX;

    /* RTL metrics depend on the stock layout. Capture them for the whole
     * request before changing the font engine to square cache dimensions. */
    cursor = utf8;
    while (cursor < end) {
        unsigned short text[2];
        struct ov48b_text_metrics metrics = {0};
        unsigned int index;

        code = x70_utf8_next(&cursor, end);
        if (code < 0x0590u || code > 0x05ffu) continue;
        index = code - 0x0590u;
        if (state->rtl_advances[index] != USHRT_MAX) continue;
        text[0] = (unsigned short)code;
        text[1] = 0;
        if (stock_advance(text, X70_GLYPH_WIDTH(size), &metrics)) {
            FM_StockGlyphs_debug_state[0] = metrics.width;
            FM_StockGlyphs_debug_state[1] = metrics.height;
            FM_StockGlyphs_debug_state[2] = code;
            FM_StockGlyphs_debug_stage = 103;
            goto release_scratch;
        }
        state->rtl_advances[index] = (unsigned short)metrics.width;
    }

    glyph_configuration(&state->glyph, size);
    if (!ov48b_configure_font(&state->glyph)) {
        FM_StockGlyphs_debug_stage = 105;
        x70_glyphs_restore_configuration(&state->saved);
        goto release_scratch;
    }
    *context = state;
    return 0;
release_scratch:
    return_scratch();
    return -1;
}

static int rasterize(unsigned int code, unsigned int size,
                         struct x70_glyph_bitmap **bitmap, void *context)
{
    struct RasterContext *state = context;
    int result;
    if ((unsigned int)ov48b_font_engine.handle != state->active_handle) return -1;
    result = rasterize_codepoint(*bitmap, code, size,
        code >= 0x0590u && code <= 0x05ffu ?
            state->rtl_advances[code - 0x0590u] : UINT_MAX,
        &state->saved, &state->glyph);
    if (!result && FM_GlyphCoverage_isPictogram(code)) result = FM_GlyphCoverage_stretchToLCD(*bitmap);
    if (result) {
        FM_StockGlyphs_debug_state[0] = code;
        FM_StockGlyphs_debug_stage = 106;
    }
    return result;
}

static int end_raster(void *context)
{
    struct RasterContext *state = context;
    int result = 0;
    if ((unsigned int)ov48b_font_engine.handle != state->active_handle) {
        FM_StockGlyphs_debug_stage = 92;
        result = -1;
    }
    if (x70_glyphs_restore_configuration(&state->saved)) {
        FM_StockGlyphs_debug_stage = 93;
        result = -1;
    } else FM_StockGlyphs_debug_stage = result ? 94 : 95;
    return_scratch();
    return result;
}

static const struct x70_glyph_rasterizer stock_rasterizer = {
    .begin = begin_raster,
    .rasterize = rasterize,
    .end = end_raster,
};

const struct x70_glyph_rasterizer *x70_glyphs_rasterizer(void)
{
    return &stock_rasterizer;
}
