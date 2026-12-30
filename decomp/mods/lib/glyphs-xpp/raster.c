/* Target-owned rasterization; the atlas, UTF-8 decoding, packing and eviction
 * stay in lib/glyphs. Call only on the serialized native font owner. */
#include "x70mod.h"
#include "xt20_crumbs.h"
#include "x70_glyphs.h"
#include "native_font.h"

#ifdef __arm__
#include "glyphs_xpp_target.generated.h"
extern int dispatch_current_task(void);
#endif

#define FM_FONT_MAX_SIZE 100u
/* Wide stock glyphs (the film simulation logos: STANDARD is 134 by 35 pixels
 * at size 35) fit the buffer by area; the atlas takes up to its page width. */
#define FM_FONT_MAX_WIDTH (X70_GLYPHS_PAGE - 2u)
#define FM_FONT_GUARD 32u
#ifdef FM_GLYPH_BUFFERS_IN_POOL
/* The stock request buffer and the coverage plane are one block of the graphics-pool reservation
 * (lib/memory/xp4/graphics), taken by the first batch on the font callback task. A batch that cannot take
 * it answers X70_GLYPHS_BUSY, the atlas's retry result, so no blank glyph is cached. The pool is
 * uncached and identity mapped: stock's writes and the atlas's reads see the same bytes. */
#include "fm_graphics_pool.h"
struct FM_glyph_buffers {
    unsigned char argb[FM_FONT_MAX_SIZE * FM_FONT_MAX_SIZE * 4 + 2 * FM_FONT_GUARD];
    unsigned char alpha[FM_FONT_MAX_SIZE * FM_FONT_MAX_SIZE];
};
static struct FM_glyph_buffers *FM_buffers;
#define FM_argb (FM_buffers->argb)
#define FM_alpha (FM_buffers->alpha)
static int FM_buffers_ready(void)
{
    if (!FM_buffers) FM_buffers = FM_graphics_pool_data(sizeof *FM_buffers);
    return FM_buffers != 0;
}
#else
static unsigned char FM_argb[FM_FONT_MAX_SIZE * FM_FONT_MAX_SIZE * 4 + 2 * FM_FONT_GUARD] X70_DATA_REGION_BULK(FM_argb);
static unsigned char FM_alpha[FM_FONT_MAX_SIZE * FM_FONT_MAX_SIZE] X70_DATA_REGION_BULK(FM_alpha);
static int FM_buffers_ready(void) { return 1; }
#endif
static unsigned int FM_font_busy;
/* The last glyph stock could not rasterize, for tools: its code point and size,
 * the step that refused it (1 metrics, 2 raster, 3 guard, 4 coverage, 5 setup)
 * and stock's metrics. */
volatile struct { unsigned int count, code, size, reason, width, height; } FM_glyphFailure;
/* The task of the last call that did not run on the font owner, for tools. */
volatile unsigned int FM_glyphUnexpectedTask;

static int FM_fail(unsigned int code, unsigned int size, unsigned int reason,
                   const unsigned int *metrics)
{
    FM_glyphFailure.code = code;
    FM_glyphFailure.size = size;
    FM_glyphFailure.reason = reason;
    FM_glyphFailure.width = metrics ? metrics[0] : 0;
    FM_glyphFailure.height = metrics ? metrics[1] : 0;
    ++FM_glyphFailure.count;
    return -1;
}
static const unsigned int FM_keys[] = {1, 2, 3, 4, 5, 20, 21, 23, 24, 47, 40, 42};

/* Stock receives only these two configurations. The audit can name each
 * exact object without authorizing reads of the private saved metadata. */
static struct FM_XppFontConfiguration FM_XppGlyphConfiguration;
static struct FM_XppFontConfiguration FM_XppGlyphSavedConfiguration;

struct FM_FontSaved {
    unsigned int options[12];
    unsigned char colors[12];
    void *handle;
};

/* The current batch's capture; FM_end puts it back. */
static struct FM_FontSaved FM_saved;

static unsigned int FM_color(const unsigned char *bytes)
{
    return bytes[0] | (unsigned int)bytes[1] << 8 |
        (unsigned int)bytes[2] << 16 | (unsigned int)bytes[3] << 24;
}

/* The configuration stock's captured options and colors describe. */
static void FM_configuration(const struct FM_FontSaved *saved,
                             struct FM_XppFontConfiguration *c)
{
    *c = (struct FM_XppFontConfiguration){0};
    c->width = saved->options[0]; c->height = saved->options[1];
    c->background_style = saved->options[2];
    c->italic = saved->options[3]; c->underline = saved->options[4];
    c->mode = saved->options[5]; c->advance = saved->options[6];
    c->underline_position = saved->options[7]; c->underline_width = saved->options[8];
    c->format = (int)saved->options[9];
    c->colors[0] = FM_color(saved->colors + (c->mode ? 4 : 0));
    c->colors[1] = FM_color(saved->colors + 8);
    c->colors[2] = c->mode ? FM_color(saved->colors) : 0;
}

/* Stock's configuration from the first successful batch: the fallback when a
 * restore cannot put the per-call capture back. */
static struct FM_FontSaved FM_default;
static int FM_default_valid;

static int FM_capture(struct FM_FontSaved *saved)
{
    struct FM_XppFontConfiguration *c = &FM_XppGlyphSavedConfiguration;
    saved->handle = focal_font_active_handle;
    /* Only the booted English kind-4 path has native acceptance so far. */
    if (!saved->handle || ((const unsigned int *)saved->handle)[3] != 4) return -1;
    for (unsigned int i = 0; i < 12; ++i) {
        int value = overlay_font_object_get_option(saved->handle, FM_keys[i]);
        if (value < 0) return -1;
        saved->options[i] = (unsigned int)value;
        saved->colors[i] = focal_font_colors[i];
    }
    if (saved->options[5] > 1) return -1;
    FM_configuration(saved, c);
    if (focal_font_active_handle != saved->handle) return -1;
    if (!FM_default_valid) {
        FM_default = *saved;
        FM_default_valid = 1;
    }
    return 0;
}

static int FM_restore_configuration(const struct FM_FontSaved *saved,
                                    const struct FM_XppFontConfiguration *c)
{
    /* A caller that changes the language/handle concurrently violates ownership.
     * Refuse to apply an old configuration to a different font handle. */
    if (!saved->handle || focal_font_active_handle != saved->handle) return -1;
    if (ov48b_configure_font(c) != 1) return -1;
    for (unsigned int i = 0; i < 12; ++i)
        if (overlay_font_object_get_option(saved->handle, FM_keys[i]) != (int)saved->options[i] ||
            focal_font_colors[i] != saved->colors[i]) return -1;
    return 0;
}

static int FM_restore(const struct FM_FontSaved *saved)
{
    return FM_restore_configuration(saved, &FM_XppGlyphSavedConfiguration);
}

/* Give stock's font configuration back after a batch: the per-call capture,
 * retried once, then the configuration captured at first use. A partial native
 * failure must never leave Focal's glyph format installed for a stock draw.
 * The fallback reuses the declared saved-configuration object. */
static int FM_restore_stock__crumbed(void)
{
    if (!FM_restore(&FM_saved)) return 0;
    if (!FM_restore(&FM_saved)) return 0;
    if (FM_default_valid) {
        FM_configuration(&FM_default, &FM_XppGlyphSavedConfiguration);
        if (!FM_restore_configuration(&FM_default, &FM_XppGlyphSavedConfiguration))
            return 0;
    }
    return -1;
}
static int FM_restore_stock(void)
{
    int result; xt20_crumb(18u, 0u); result = FM_restore_stock__crumbed(); xt20_crumb(18u, 1u); return result;
}


/* The English stock font has a blank spacer where the rating stars U+2605/U+2606
 * should be, so a page that writes them draws no value. The same stock font
 * carries its star artwork as private-use glyphs; draw those instead. Shared
 * pages keep writing the Unicode stars, which the browser backend draws from
 * its Canvas font. U+2014 (the empty-value dash) has no ink either: draw the
 * plain hyphen the font has. */
static unsigned int FM_stock_code(unsigned int code)
{
    return code == 0x2605u ? 0xf112u : code == 0x2606u ? 0xf114u :
           code == 0x2014u ? 0x2du : code;
}

static int FM_rasterize_stock(struct x70_glyph_bitmap *cell, unsigned int code,
                              unsigned int size, void *owner)
{
    unsigned short text[3] = {0, 0, 0};
    unsigned int metrics[3] = {0, 0, 0}, bytes;
    struct FM_XppFontRequest request;
    if (code <= 0x20u) {
        text[0] = 'n';
        if (ov48b_get_text_metrics(text, metrics) != 1 || metrics[0] / 2u > 255 ||
            focal_font_active_handle != owner) return -1;
        cell->advance = (metrics[0] / 2u) * X70_GLYPH_SUBPIXEL;
        return 0;
    }
    const unsigned int stock = FM_stock_code(code);
    if (stock <= 0xffffu) text[0] = (unsigned short)stock;
    else {
        unsigned int value = stock - 0x10000u;
        text[0] = (unsigned short)(0xd800u + (value >> 10));
        text[1] = (unsigned short)(0xdc00u + (value & 0x3ffu));
    }
    if (ov48b_get_text_metrics(text, metrics) != 1 || focal_font_active_handle != owner ||
        metrics[0] > FM_FONT_MAX_WIDTH || metrics[1] > FM_FONT_MAX_SIZE ||
        metrics[0] * metrics[1] > FM_FONT_MAX_SIZE * FM_FONT_MAX_SIZE)
        return FM_fail(code, size, 1, metrics);
    if (!metrics[0] || !metrics[1]) {
        cell->advance = metrics[0] * X70_GLYPH_SUBPIXEL;
        return 0;
    }
    bytes = metrics[0] * metrics[1] * 4;
    for (unsigned int i = 0; i < FM_FONT_GUARD; ++i) {
        FM_argb[i] = 0xa5;
        FM_argb[FM_FONT_GUARD + bytes + i] = 0x5a;
    }
    /* Stock callers prefill their output. Opaque black is zero coverage. */
    for (unsigned int i = 0; i < bytes; i += 4) {
        FM_argb[FM_FONT_GUARD + i] = 255;
        FM_argb[FM_FONT_GUARD + i + 1] = 0;
        FM_argb[FM_FONT_GUARD + i + 2] = 0;
        FM_argb[FM_FONT_GUARD + i + 3] = 0;
    }
    request = (struct FM_XppFontRequest){bytes, FM_argb + FM_FONT_GUARD, 0, 0};
    if (focal_font_rasterize(text, &request, 0) != 1 || focal_font_active_handle != owner)
        return FM_fail(code, size, 2, metrics);
    for (unsigned int i = 0; i < FM_FONT_GUARD; ++i)
        if (FM_argb[i] != 0xa5 || FM_argb[FM_FONT_GUARD + bytes + i] != 0x5a)
            return FM_fail(code, size, 3, metrics);
    for (unsigned int i = 0; i < bytes / 4; ++i) {
        const unsigned char *pixel = FM_argb + FM_FONT_GUARD + i * 4;
        /* The checked caller-buffer ABI is A,R,G,B, not GL readback RGBA. */
        if (pixel[0] != 255 || pixel[1] != pixel[2] || pixel[1] != pixel[3])
            return FM_fail(code, size, 4, metrics);
        FM_alpha[i] = pixel[1];
    }
    cell->width = metrics[0];
    cell->height = metrics[1];
    cell->advance = metrics[0] * X70_GLYPH_SUBPIXEL;
    cell->alpha = FM_alpha;
    return 0;
}

/* Symbols the English stock font has no ink for and no artwork to borrow:
 * the four solid triangles, the solid diamond and the ellipsis. */
static int FM_drawn_symbol(unsigned int code)
{
    return code == 0x25b2u || code == 0x25bcu || code == 0x25c0u || code == 0x25b6u ||
           code == 0x25c6u || code == 0x2026u;
}

/* Whether a point is inside the symbol; u and v run over 0..2*extent. */
static int FM_symbol_inside(unsigned int code, int u, int v, int extent)
{
    const int du = u < extent ? extent - u : u - extent;
    const int dv = v < extent ? extent - v : v - extent;
    switch (code) {
    case 0x25b2u: return 2 * du <= v;
    case 0x25bcu: return 2 * du <= 2 * extent - v;
    case 0x25c0u: return 2 * dv <= u;
    case 0x25b6u: return 2 * dv <= 2 * extent - u;
    default: return du + dv <= extent;
    }
}

/* Draws a symbol into a cell of the stock font's own line height, on the rows
 * its capital H covers, so it sits on the line like the letters beside it. */
static int FM_rasterize_symbol(struct x70_glyph_bitmap *cell, unsigned int code,
                               unsigned int size, void *owner)
{
    if (FM_rasterize_stock(cell, 'H', size, owner)) return -1;
    if (!cell->alpha) return 0;
    const unsigned int height = cell->height, stride = cell->width;
    unsigned int top = height, bottom = 0;
    for (unsigned int y = 0; y < height; ++y)
        for (unsigned int x = 0; x < stride; ++x)
            if (FM_alpha[y * stride + x] >= 128u) {
                if (y < top) top = y;
                bottom = y + 1;
                break;
            }
    if (bottom <= top) return FM_fail(code, size, 4, 0);
    const unsigned int rows = bottom - top;
    const unsigned int dot = rows < 14u ? 2u : rows / 7u;
    const unsigned int ink = code == 0x2026u ? 7u * dot : rows * 7u / 8u + !(rows * 7u / 8u);
    const unsigned int margin = rows / 8u + 1u, width = ink + 2u * margin;
    if (width > FM_FONT_MAX_WIDTH || width * height > sizeof(FM_alpha))
        return FM_fail(code, size, 1, 0);
    for (unsigned int i = 0; i < width * height; ++i) FM_alpha[i] = 0;
    if (code == 0x2026u) {
        for (unsigned int y = bottom > dot ? bottom - dot : 0; y < bottom; ++y)
            for (unsigned int i = 0; i < 3u * dot; ++i)
                FM_alpha[y * width + margin + i + i / dot * 2u * dot] = 255;
    } else {
        const unsigned int first = top + (rows - ink) / 2u;
        /* Four by four samples a pixel, at odd eighths so no sample is on an edge
         * of the grid; the symbol spans 8 * ink of these units. */
        for (unsigned int y = 0; y < ink; ++y)
            for (unsigned int x = 0; x < ink; ++x) {
                unsigned int hits = 0;
                for (unsigned int s = 0; s < 16u; ++s)
                    hits += (unsigned int)FM_symbol_inside(code,
                        (int)(8u * x + 2u * (s & 3u) + 1u), (int)(8u * y + 2u * (s >> 2) + 1u),
                        (int)(4u * ink));
                FM_alpha[(first + y) * width + margin + x] = (unsigned char)(hits * 255u / 16u);
            }
    }
    cell->width = width;
    cell->advance = width * X70_GLYPH_SUBPIXEL;
    return 0;
}

static int FM_rasterize(struct x70_glyph_bitmap *cell, unsigned int code,
                        unsigned int size, void *owner)
{
    return FM_drawn_symbol(code) ? FM_rasterize_symbol(cell, code, size, owner)
                                 : FM_rasterize_stock(cell, code, size, owner);
}

static int FM_begin__crumbed(const char *utf8, unsigned int length, unsigned int size,
                    void **context)
{
    unsigned int height = X70_GLYPH_HEIGHT(size), width = X70_GLYPH_WIDTH(size);
    if (!utf8 || !length || !height || !width || width > height ||
        height > FM_FONT_MAX_SIZE || size > 0xffffu)
        return FM_fail(utf8 && length ? (unsigned char)utf8[0] : 0, size, 5, 0);
#ifdef __arm__
    /* Run between messages on the target's font callback task. Reconfiguring
     * the engine from another task can interrupt a stock draw. */
    const unsigned int task = (unsigned int)dispatch_current_task();
    if ((task & 0xffffu) != GLYPHS_XPP_GLYPH_CALLBACK_TASK) {
        FM_glyphUnexpectedTask = task;
        return X70_GLYPHS_BUSY;
    }
#endif
    if (!FM_buffers_ready()) return X70_GLYPHS_BUSY;
    if (__sync_lock_test_and_set(&FM_font_busy, 1)) return X70_GLYPHS_BUSY;
    if (FM_capture(&FM_saved)) goto fail;
    FM_XppGlyphConfiguration = (struct FM_XppFontConfiguration){
        .width = width, .height = height, .colors = {0xffffffffu, 0xff000000u}, .format = 2,
    };
    if (ov48b_configure_font(&FM_XppGlyphConfiguration) != 1) {
        (void)FM_restore_stock();
        goto fail;
    }
    *context = FM_saved.handle;
    return 0;
fail:
    __sync_lock_release(&FM_font_busy);
    return -1;
}
static int FM_begin(const char *utf8, unsigned int length, unsigned int size, void **context)
{
    int result; xt20_crumb(16u, 0u); result = FM_begin__crumbed(utf8, length, size, context); xt20_crumb(16u, 1u); return result;
}


static int FM_raster(unsigned int code, unsigned int size,
                     struct x70_glyph_bitmap **cell, void *context)
{
    static struct x70_glyph_bitmap output;
    output = (struct x70_glyph_bitmap){0};
    *cell = &output;
    return FM_rasterize(&output, code, size, context);
}

static int FM_end__crumbed(void *context)
{
    (void)context;
    int result = FM_restore_stock() ? -1 : 0;
    __sync_lock_release(&FM_font_busy);
    return result;
}
static int FM_end(void *context)
{
    int result; xt20_crumb(17u, 0u); result = FM_end__crumbed(context); xt20_crumb(17u, 1u); return result;
}


static const struct x70_glyph_rasterizer FM_rasterizer = {
    .begin = FM_begin,
    .rasterize = FM_raster,
    .end = FM_end,
};

const struct x70_glyph_rasterizer *x70_glyphs_rasterizer(void)
{
    return &FM_rasterizer;
}
