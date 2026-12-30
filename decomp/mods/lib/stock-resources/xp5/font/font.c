/* X-Processor 5: stock's resident font as lib/glyphs' rasterizer.
 *
 * Stock's UI library keeps a font engine whose outline fonts sit in memory:
 * the font of the camera's language (one of seven files, loaded when the
 * language changes) and stock's picture font (FONT_ICON.FDL, the private
 * use characters). Stock draws a text by setting the engine's text
 * configuration (cell size, colors, mode), asking the text's size and then
 * rasterizing it into a buffer of its own as 32-bit pixels, blended from
 * the background to the foreground color through the engine's 16-step
 * coverage ramp. This part does the same for one character at a time into
 * the caller's scratch: white on a transparent background, so each byte of
 * a pixel is the coverage stock's own drawing would have.
 *
 * The configuration is the engine's only state a caller changes. begin
 * reads it back through the engine's option getter (and the color bytes
 * the engine keeps) and end sets it again, the way the X70 rasterizer
 * (lib/stock-resources/exr2/glyphs) does with the same engine. The engine is not reentrant:
 * everything runs on the UI library's task, where stock's own text calls
 * run, and never inside one of them.
 *
 * Read and run in the emulator only; nothing here has run on a camera. */
#include <stdint.h>
#include "../../include/fm_stock_resources_font.h"
#include "x70_glyphs.h"
#include "stock_resources_xp5_font_target.generated.h"

/* The engine's text configuration, as stock's configure routine reads it. */
struct configuration {
    uint32_t width, height;
    int32_t mode;
    uint32_t advance;
    uint8_t colors[12];
    uint32_t background_style;
    int32_t italic, underline;
    uint32_t underline_position, underline_width;
    int32_t format;
};
_Static_assert(sizeof(struct configuration) == 0x34, "stock's configuration is 0x34 bytes");

struct text_size {
    uint32_t width, height, auxiliary;
};

/* Stock's raster request: the buffer's bytes, the buffer, and extra columns
 * and rows around the text. */
struct raster_request {
    uint32_t bytes;
    uint32_t reserved;
    uint32_t *pixels;
    uint32_t extra_width, extra_height;
};
_Static_assert(sizeof(struct raster_request) == 0x18, "stock's raster request is 0x18 bytes");

typedef int (*configure_fn)(const struct configuration *configuration);
typedef int (*size_fn)(const uint16_t *text, struct text_size *size);
typedef int (*raster_fn)(const uint16_t *text, struct raster_request *request, uint64_t unused);
typedef int (*option_fn)(void *handle, uint32_t key);

enum {
    /* The engine's cell sizes (stock's configure refuses others). */
    CELL_LIMIT = 100,
    /* A character's picture may be wider than its cell (a film logo). */
    WIDTH_FACTOR = 4,
    /* The widest run (FM_StockResources_fontRasterizeRun), in pixels. */
    RUN_WIDTH_LIMIT = 1024,
    /* Option keys of the engine's getter, as the configure routine sets them. */
    OPTION_WIDTH = 1,
    OPTION_HEIGHT = 2,
    OPTION_BACKGROUND = 3,
    OPTION_ITALIC = 4,
    OPTION_UNDERLINE = 5,
    OPTION_EDGE = 20,
    OPTION_EDGE_ADVANCE = 21,
    OPTION_UNDERLINE_POSITION = 23,
    OPTION_UNDERLINE_WIDTH = 24,
    OPTION_FORMAT = 47,
    /* Stock's format for a plain (not outlined) text. */
    FORMAT_PLAIN = 2,
    /* The engine's font classes: seven language files. */
    CLASS_LIMIT = 6,
};

/* What the part did, for a probe's dump. */
struct FM_StockResources_fontDebugState {
    uint32_t stage, batches, glyphs, failures, last_code;
    uint32_t last_width, last_height;
};
struct FM_StockResources_fontDebugState FM_StockResources_fontDebug;

static struct {
    unsigned char *scratch;
    unsigned int bytes;
    struct configuration saved, glyph;
    void *handle;
    unsigned int active;
} batch;

static struct x70_glyph_bitmap cell;

static void *engine_handle(void)
{
    return *(void *const volatile *)(uintptr_t)STOCK_RESOURCES_XP5_FONT_STOCK_FONT_HANDLE;
}

static int engine_class(void)
{
    return *(const volatile int32_t *)(uintptr_t)STOCK_RESOURCES_XP5_FONT_STOCK_FONT_CLASS;
}

/* Foreground, edge and background, four bytes each, as the configure
 * routine stores them. */
static const volatile uint8_t *engine_colors(void)
{
    return (const volatile uint8_t *)(uintptr_t)STOCK_RESOURCES_XP5_FONT_STOCK_FONT_COLORS;
}

static int ready(void)
{
    int font_class;
    if (*(const volatile uint8_t *)(uintptr_t)STOCK_RESOURCES_XP5_FONT_UILIB_TEXT_READY != 1)
        return 0;
    font_class = engine_class();
    return engine_handle() && font_class >= 0 && font_class <= CLASS_LIMIT;
}

unsigned int FM_StockResources_fontIdentity(void)
{
    return ready() ? (unsigned int)engine_class() + 1u : 0u;
}

unsigned int FM_StockResources_fontScratchBytes(unsigned int size)
{
    unsigned int width = X70_GLYPH_WIDTH(size), height = X70_GLYPH_HEIGHT(size);
    if (!width || !height || width > CELL_LIMIT || height > CELL_LIMIT) return 0;
    /* The engine's 32-bit picture and its one-byte coverage. */
    return WIDTH_FACTOR * width * height * 5u;
}

void FM_StockResources_fontSetScratch(void *scratch, unsigned int bytes)
{
    batch.scratch = scratch;
    batch.bytes = scratch ? bytes : 0u;
}

static int option(void *handle, uint32_t key, uint32_t *value)
{
    int answer = ((option_fn)(uintptr_t)STOCK_RESOURCES_XP5_FONT_STOCK_FONT_OPTION_GET)(handle, key);
    if (answer < 0) return -1;
    *value = (uint32_t)answer;
    return 0;
}

static void clear(struct configuration *configuration)
{
    unsigned int i;
    configuration->width = configuration->height = 0;
    configuration->mode = 0;
    configuration->advance = 0;
    for (i = 0; i < sizeof configuration->colors; ++i) configuration->colors[i] = 0;
    configuration->background_style = 0;
    configuration->italic = configuration->underline = 0;
    configuration->underline_position = configuration->underline_width = 0;
    configuration->format = 0;
}

/* Stock's configuration now, read back as configure would be given it. */
static int capture(void *handle, struct configuration *configuration)
{
    const volatile uint8_t *colors = engine_colors();
    uint32_t edge, edge_advance, background, value;
    unsigned int i;
    clear(configuration);
    if (option(handle, OPTION_WIDTH, &configuration->width) ||
        option(handle, OPTION_HEIGHT, &configuration->height)) return -1;
    if (option(handle, OPTION_ITALIC, &value)) return -1;
    configuration->italic = (int32_t)value;
    if (option(handle, OPTION_UNDERLINE, &value)) return -1;
    configuration->underline = (int32_t)value;
    if (option(handle, OPTION_UNDERLINE_POSITION, &configuration->underline_position) ||
        option(handle, OPTION_UNDERLINE_WIDTH, &configuration->underline_width)) return -1;
    if (option(handle, OPTION_FORMAT, &value)) return -1;
    configuration->format = (int32_t)value;
    if (option(handle, OPTION_EDGE, &edge) || option(handle, OPTION_EDGE_ADVANCE, &edge_advance) ||
        option(handle, OPTION_BACKGROUND, &background)) return -1;
    if (edge == 0) {
        configuration->mode = 0;
        configuration->background_style = background;
        for (i = 0; i < 4; ++i) {
            configuration->colors[i] = colors[i];
            configuration->colors[4 + i] = colors[8 + i];
        }
    } else if (edge == 1) {
        configuration->mode = 1;
        configuration->advance = edge_advance;
        for (i = 0; i < 4; ++i) {
            configuration->colors[i] = colors[4 + i];
            configuration->colors[4 + i] = colors[8 + i];
            configuration->colors[8 + i] = colors[i];
        }
    } else {
        return -1;
    }
    return 0;
}

static int configure(const struct configuration *configuration)
{
    return ((configure_fn)(uintptr_t)STOCK_RESOURCES_XP5_FONT_STOCK_FONT_CONFIGURE)(configuration)
        ? 0 : -1;
}

static int begin(const char *utf8, unsigned int length, unsigned int size, void **context)
{
    unsigned int width = X70_GLYPH_WIDTH(size), height = X70_GLYPH_HEIGHT(size), i;
    (void)utf8;
    (void)length;
    if (batch.active) return X70_GLYPHS_BUSY;
    FM_StockResources_fontDebug.stage = 1;
    if (!ready() || !batch.scratch || !width || !height ||
        width > CELL_LIMIT || height > CELL_LIMIT) return -1;
    batch.handle = engine_handle();
    FM_StockResources_fontDebug.stage = 2;
    if (capture(batch.handle, &batch.saved)) return -1;
    clear(&batch.glyph);
    batch.glyph.width = width;
    batch.glyph.height = height;
    /* White, fully opaque, on a transparent background. */
    for (i = 0; i < 4; ++i) batch.glyph.colors[i] = 0xff;
    batch.glyph.format = FORMAT_PLAIN;
    FM_StockResources_fontDebug.stage = 3;
    if (configure(&batch.glyph)) {
        (void)configure(&batch.saved);
        return -1;
    }
    batch.active = 1;
    ++FM_StockResources_fontDebug.batches;
    FM_StockResources_fontDebug.stage = 4;
    *context = &batch;
    return 0;
}

/* One character as stock's text (UTF-16, zero-terminated). */
static unsigned int encode(unsigned int code, uint16_t text[3])
{
    if (!code || code > 0x10ffffu || (code >= 0xd800u && code <= 0xdfffu)) return 0;
    if (code < 0x10000u) {
        text[0] = (uint16_t)code;
        text[1] = 0;
        return 1;
    }
    code -= 0x10000u;
    text[0] = (uint16_t)(0xd800u + (code >> 10));
    text[1] = (uint16_t)(0xdc00u + (code & 0x3ffu));
    text[2] = 0;
    return 2;
}

/* Stock's text (UTF-16, zero-terminated) as one cell: its advance is the
 * engine's width of the whole text in lib/glyphs' 1/8 pixel units
 * (X70_GLYPH_SUBPIXEL; the engine answers whole pixels), its ink cropped to
 * one-byte coverage from the pen and the line's top. Inside a batch. */
static int raster_text(const uint16_t *text, struct x70_glyph_bitmap *out)
{
    struct text_size measured = {0, 0, 0};
    struct raster_request request;
    uint32_t *pixels;
    unsigned char *alpha;
    unsigned int width, height, words, x, y, left, top, right, bottom, found;
    FM_StockResources_fontDebug.stage = 10;
    if (engine_handle() != batch.handle) return -1;
    FM_StockResources_fontDebug.stage = 11;
    if (!((size_fn)(uintptr_t)STOCK_RESOURCES_XP5_FONT_STOCK_FONT_TEXT_SIZE)(text, &measured))
        return -1;
    width = measured.width;
    height = measured.height;
    FM_StockResources_fontDebug.last_width = width;
    FM_StockResources_fontDebug.last_height = height;
    out->advance = width * X70_GLYPH_SUBPIXEL;
    out->texels_per_pixel = 1;
    out->left = out->top = 0;
    out->width = out->height = 0;
    out->alpha = 0;
    if (!width || !height) return 0;
    FM_StockResources_fontDebug.stage = 12;
    if (width > RUN_WIDTH_LIMIT || height > 2u * CELL_LIMIT) return -1;
    words = width * height;
    if (words * 5u > batch.bytes || ((uintptr_t)batch.scratch & 3u)) return -1;
    pixels = (uint32_t *)(void *)batch.scratch;
    alpha = batch.scratch + words * 4u;
    for (x = 0; x < words; ++x) pixels[x] = 0;
    request.bytes = words * 4u;
    request.reserved = 0;
    request.pixels = pixels;
    request.extra_width = request.extra_height = 0;
    FM_StockResources_fontDebug.stage = 13;
    if (!((raster_fn)(uintptr_t)STOCK_RESOURCES_XP5_FONT_STOCK_FONT_RASTER)(text, &request, 0))
        return -1;
    /* The ink's bounds: the low byte of each pixel is its coverage. */
    left = width;
    top = height;
    right = bottom = 0;
    found = 0;
    for (y = 0; y < height; ++y)
        for (x = 0; x < width; ++x)
            if (pixels[y * width + x] & 0xffu) {
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
                found = 1;
            }
    if (found) {
        unsigned int ink_width = right - left + 1u, ink_height = bottom - top + 1u;
        for (y = 0; y < ink_height; ++y)
            for (x = 0; x < ink_width; ++x)
                alpha[y * ink_width + x] =
                    (unsigned char)(pixels[(top + y) * width + left + x] & 0xffu);
        out->left = (int)left;
        out->top = (int)top;
        out->width = ink_width;
        out->height = ink_height;
        out->alpha = alpha;
    }
    FM_StockResources_fontDebug.stage = 14;
    return 0;
}

static int rasterize(unsigned int code, unsigned int size, struct x70_glyph_bitmap **glyph,
                     void *context)
{
    uint16_t text[3];
    (void)size;
    if (context != &batch || !batch.active) return -1;
    FM_StockResources_fontDebug.last_code = code;
    if (!encode(code, text) || raster_text(text, &cell) ||
        cell.advance > WIDTH_FACTOR * CELL_LIMIT * X70_GLYPH_SUBPIXEL) {
        ++FM_StockResources_fontDebug.failures;
        return -1;
    }
    ++FM_StockResources_fontDebug.glyphs;
    *glyph = &cell;
    return 0;
}

static int end(void *context)
{
    int result = 0;
    if (context != &batch || !batch.active) return -1;
    if (engine_handle() != batch.handle) result = -1;
    if (configure(&batch.saved)) result = -1;
    batch.active = 0;
    FM_StockResources_fontDebug.stage = result ? 21 : 20;
    return result;
}

static const struct x70_glyph_rasterizer rasterizer = {
    .begin = begin,
    .rasterize = rasterize,
    .end = end,
};

const struct x70_glyph_rasterizer *FM_StockResources_fontRasterizer(void)
{
    return &rasterizer;
}

/* UTF-8 to stock's UTF-16 text, zero-terminated: the count of units, or 0
 * for an empty, malformed or too long text. */
static unsigned int run_text(const char *utf8, unsigned int length, uint16_t *text,
                             unsigned int capacity)
{
    const char *cursor = utf8, *finish = utf8 + length;
    unsigned int count = 0;
    while (cursor < finish) {
        uint16_t units[3];
        unsigned int code = x70_utf8_next(&cursor, finish), n, i;
        if (code == 0xfffdu || !(n = encode(code, units)) || count + n + 1u > capacity) return 0;
        for (i = 0; i < n; ++i) text[count++] = units[i];
    }
    if (!count) return 0;
    text[count] = 0;
    return count;
}

int FM_StockResources_fontRasterizeRun(const char *utf8, unsigned int length, unsigned int size,
                                       struct x70_glyph_bitmap *out)
{
    static uint16_t text[FM_STOCK_RESOURCES_FONT_RUN_UNITS + 1u];
    void *context = 0;
    int result;
    if (!utf8 || !out || !run_text(utf8, length, text, sizeof text / sizeof text[0])) return -1;
    result = begin(utf8, length, size, &context);
    if (result) return result;
    result = raster_text(text, out) ? -1 : 0;
    if (result) ++FM_StockResources_fontDebug.failures;
    if (end(context)) result = -1;
    return result;
}
