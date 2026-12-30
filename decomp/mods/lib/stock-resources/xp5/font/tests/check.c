/* The X-Processor 5 font part against a stand-in for stock's font engine.
 *
 * The stand-in keeps a text configuration as stock's engine does: configure
 * stores it (and the color bytes, as stock's routine orders them), the
 * option getter answers its fields, the text size answers per character,
 * and the raster call writes the character's picture through a 16-step
 * ramp from the background to the foreground color. The check holds the
 * part to: stock's configuration is set back exactly after a batch, the
 * glyph configuration is white at the glyph size, the coverage is the
 * picture's ink cropped and placed from the pen and the line's top, the
 * advance is stock's width, and the part refuses what it cannot do. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fm_stock_resources_font.h"
#include "x70_glyphs.h"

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
struct text_size {
    uint32_t width, height, auxiliary;
};
struct raster_request {
    uint32_t bytes;
    uint32_t reserved;
    uint32_t *pixels;
    uint32_t extra_width, extra_height;
};

volatile uint8_t check_ready = 1;
static int engine;
void *volatile check_handle = &engine;
volatile int32_t check_class = 5;
volatile uint8_t check_colors[12];

static struct configuration current;
static unsigned int configures, rasters;

int check_option(void *handle, uint32_t key)
{
    assert(handle == check_handle);
    switch (key) {
    case 1: return (int)current.width;
    case 2: return (int)current.height;
    case 3: return current.mode ? 0 : (int)current.background_style;
    case 4: return current.italic;
    case 5: return current.underline;
    case 20: return current.mode;
    case 21: return (int)current.advance;
    case 23: return (int)current.underline_position;
    case 24: return (int)current.underline_width;
    case 47: return current.format;
    default: return -1;
    }
}

int check_configure(const struct configuration *configuration)
{
    unsigned int i;
    ++configures;
    if (!configuration->width || configuration->width > 100 || !configuration->height ||
        configuration->height > 100) return 0;
    current = *configuration;
    if (!current.mode) current.advance = 0;
    for (i = 0; i < 4; ++i) {
        check_colors[i] = current.mode ? configuration->colors[8 + i] : configuration->colors[i];
        check_colors[4 + i] = current.mode ? configuration->colors[i] : 0;
        check_colors[8 + i] = configuration->colors[4 + i];
    }
    return 1;
}

/* 'A' is a cell half as wide as high with a box of ink inside; ' ' has an
 * advance and no ink; U+F454 is a picture twice as wide as its cell; 'X' is
 * a character stock cannot measure. A text of several characters is as
 * wide as their widths together, its ink one box across them. */
static int unit_width(const uint16_t *text, unsigned int *width, unsigned int *units)
{
    *units = 1;
    switch (text[0]) {
    case 'A': *width = current.height / 2 + 2; return 1;
    case ' ': *width = 5; return 1;
    case 0xf454: *width = current.height * 2; return 1;
    case 0xd83d: *width = 7; *units = 2; return text[1] >= 0xdc00 && text[1] <= 0xdfff;
    default: return 0;
    }
}

int check_size(const uint16_t *text, struct text_size *size)
{
    unsigned int at = 0, width = 0, one, units;
    while (text[at]) {
        if (!unit_width(text + at, &one, &units)) return 0;
        width += one;
        at += units;
    }
    if (!at) return 0;
    size->width = width;
    size->height = current.height;
    size->auxiliary = 0;
    return 1;
}

static uint32_t ramp(unsigned int coverage)
{
    uint32_t word = 0;
    unsigned int channel;
    for (channel = 0; channel < 4; ++channel) {
        unsigned int fg = check_colors[channel], bg = check_colors[8 + channel];
        unsigned int value = bg + (fg - bg) * coverage / 15u;
        word |= (uint32_t)(value & 0xffu) << (8 * channel);
    }
    return word;
}

int check_raster(const uint16_t *text, struct raster_request *request, uint64_t unused)
{
    struct text_size size;
    unsigned int x, y;
    ++rasters;
    assert(unused == 0 && request->extra_width == 0 && request->extra_height == 0);
    if (!check_size(text, &size)) return 0;
    assert(request->bytes >= size.width * size.height * 4u);
    for (y = 0; y < size.height; ++y)
        for (x = 0; x < size.width; ++x) {
            unsigned int coverage = 0;
            if (text[0] != ' ' && x >= 1 && x + 1 < size.width && y >= 3 && y + 2 < size.height)
                coverage = (x == 1 || y == 3) ? 8u : 15u;
            request->pixels[y * size.width + x] = ramp(coverage);
        }
    return 1;
}

static const struct configuration stock = {
    36, 36, 1, 2, {0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90, 0xa0, 0xb0, 0xc0},
    0, 0, 0, 0, 0, 2,
};

static void stock_draws(void)
{
    assert(check_configure(&stock));
}

int main(void)
{
    static unsigned char scratch[40000] __attribute__((aligned(16)));
    const struct x70_glyph_rasterizer *rasterizer = FM_StockResources_fontRasterizer();
    struct x70_glyph_bitmap *glyph = 0;
    void *context = 0;
    unsigned int before;

    stock_draws();
    assert(FM_StockResources_fontScratchBytes(30) == 4u * 30u * 30u * 5u);
    assert(FM_StockResources_fontScratchBytes(X70_GLYPH_SIZE(30, 20)) == 4u * 20u * 30u * 5u);
    assert(FM_StockResources_fontScratchBytes(101) == 0 && FM_StockResources_fontScratchBytes(0) == 0);

    /* No scratch, no batch; and nothing of stock's changed. */
    before = configures;
    assert(rasterizer->begin("A", 1, 30, &context) == -1 && configures == before);
    FM_StockResources_fontSetScratch(scratch, sizeof scratch);
    assert(FM_StockResources_fontIdentity() == 6);

    /* A batch: white on transparent at the glyph size, stock's set back after. */
    assert(rasterizer->begin("A A", 3, 30, &context) == 0);
    assert(current.width == 30 && current.height == 30 && current.mode == 0 && current.format == 2);
    assert(check_colors[0] == 0xff && check_colors[3] == 0xff && check_colors[8] == 0 && check_colors[11] == 0);
    assert(rasterizer->begin("A", 1, 30, &context) == X70_GLYPHS_BUSY);
    assert(rasterizer->rasterize('A', 30, &glyph, context) == 0 && glyph);
    assert(glyph->advance == (17) * X70_GLYPH_SUBPIXEL && glyph->left == 1 && glyph->top == 3);
    assert(glyph->width == 17 - 2 && glyph->height == 30 - 5);
    assert(glyph->alpha[0] == 0x88 && glyph->alpha[glyph->width + 1] == 0xff);
    assert(rasterizer->rasterize(' ', 30, &glyph, context) == 0);
    assert(glyph->advance == (5) * X70_GLYPH_SUBPIXEL && glyph->width == 0 && glyph->height == 0);
    assert(rasterizer->rasterize(0xf454, 30, &glyph, context) == 0 && glyph->advance == (60) * X70_GLYPH_SUBPIXEL);
    assert(glyph->width == 58 && glyph->alpha[glyph->width * 2 + 3] == 0xff);
    assert(rasterizer->rasterize(0x1f600, 30, &glyph, context) == 0 && glyph->advance == (7) * X70_GLYPH_SUBPIXEL);
    assert(rasterizer->rasterize('X', 30, &glyph, context) == -1);
    assert(rasterizer->rasterize(0xd800, 30, &glyph, context) == -1);
    assert(rasterizer->end(context) == 0);
    assert(memcmp(&current, &stock, sizeof stock) == 0);
    assert(check_colors[0] == 0x90 && check_colors[4] == 0x10 && check_colors[8] == 0x50);
    assert(rasterizer->end(context) == -1);

    /* Stock's other mode: plain text, colors in another order. */
    {
        struct configuration plain = stock;
        plain.mode = 0;
        plain.advance = 0;
        plain.background_style = 1;
        assert(check_configure(&plain));
        assert(rasterizer->begin("A", 1, 24, &context) == 0);
        assert(rasterizer->rasterize('A', 24, &glyph, context) == 0 && glyph->advance == (14) * X70_GLYPH_SUBPIXEL);
        assert(rasterizer->end(context) == 0);
        plain.colors[8] = plain.colors[9] = plain.colors[10] = plain.colors[11] = 0;
        assert(memcmp(&current, &plain, sizeof plain) == 0);
        stock_draws();
    }

    /* Scratch too small for a character: refused, stock still set back. */
    FM_StockResources_fontSetScratch(scratch, 100);
    assert(rasterizer->begin("A", 1, 30, &context) == 0);
    assert(rasterizer->rasterize('A', 30, &glyph, context) == -1);
    assert(rasterizer->end(context) == 0 && memcmp(&current, &stock, sizeof stock) == 0);
    FM_StockResources_fontSetScratch(scratch, sizeof scratch);

    /* Stock changed its font inside a batch: the batch fails and still sets back. */
    {
        static int other;
        assert(rasterizer->begin("A", 1, 30, &context) == 0);
        check_handle = &other;
        assert(rasterizer->rasterize('A', 30, &glyph, context) == -1);
        check_handle = &engine;
        assert(rasterizer->end(context) == 0);
        assert(rasterizer->begin("A", 1, 30, &context) == 0);
        check_handle = &other;
        assert(rasterizer->end(context) == -1);
        check_handle = &engine;
    }

    /* A size stock refuses, an engine without a font, the library not loaded. */
    assert(rasterizer->begin("A", 1, 101, &context) == -1);
    check_class = 7;
    assert(FM_StockResources_fontIdentity() == 0);
    assert(rasterizer->begin("A", 1, 30, &context) == -1);
    check_class = 5;
    check_ready = 0;
    assert(FM_StockResources_fontIdentity() == 0 && rasterizer->begin("A", 1, 30, &context) == -1);
    check_ready = 1;
    assert(memcmp(&current, &stock, sizeof stock) == 0);

    /* A whole run as one cell, in its own batch: the engine's width of the
     * run, its ink cropped, stock set back. */
    {
        struct x70_glyph_bitmap run = {0};
        char long_run[FM_STOCK_RESOURCES_FONT_RUN_UNITS + 2];
        before = rasters;
        assert(FM_StockResources_fontRasterizeRun("A A", 3, 30, &run) == 0);
        assert(rasters == before + 1);
        assert(run.advance == (17 + 5 + 17) * X70_GLYPH_SUBPIXEL && run.left == 1 && run.top == 3);
        assert(run.width == 39 - 2 && run.height == 30 - 5);
        assert(run.alpha[0] == 0x88 && run.alpha[run.width + 1] == 0xff);
        assert(run.alpha[run.width + run.width - 1] == 0xff);
        assert(memcmp(&current, &stock, sizeof stock) == 0);
        /* A surrogate pair inside a run. */
        assert(FM_StockResources_fontRasterizeRun("A\xf0\x9f\x98\x80", 5, 30, &run) == 0);
        assert(run.advance == (17 + 7) * X70_GLYPH_SUBPIXEL);
        /* What the engine cannot measure, malformed or empty text, a run too
         * long or too wide for the scratch, inside a batch. */
        assert(FM_StockResources_fontRasterizeRun("AX", 2, 30, &run) == -1);
        assert(memcmp(&current, &stock, sizeof stock) == 0);
        before = configures;
        assert(FM_StockResources_fontRasterizeRun("A\xe2\x82", 3, 30, &run) == -1);
        assert(FM_StockResources_fontRasterizeRun("", 0, 30, &run) == -1);
        memset(long_run, 'A', sizeof long_run);
        assert(FM_StockResources_fontRasterizeRun(long_run, FM_STOCK_RESOURCES_FONT_RUN_UNITS + 1u,
                                                  8, &run) == -1);
        assert(configures == before);
        assert(FM_StockResources_fontRasterizeRun(long_run, FM_STOCK_RESOURCES_FONT_RUN_UNITS, 8,
                                                  &run) == 0);
        assert(run.advance == (FM_STOCK_RESOURCES_FONT_RUN_UNITS * 6u) * X70_GLYPH_SUBPIXEL);
        /* Wider than any run may be. */
        assert(FM_StockResources_fontRasterizeRun(long_run, 61, 30, &run) == -1);
        assert(memcmp(&current, &stock, sizeof stock) == 0);
        FM_StockResources_fontSetScratch(scratch, 30u * 39u * 5u - 1u);
        assert(FM_StockResources_fontRasterizeRun("A A", 3, 30, &run) == -1);
        FM_StockResources_fontSetScratch(scratch, 30u * 39u * 5u);
        assert(FM_StockResources_fontRasterizeRun("A A", 3, 30, &run) == 0);
        FM_StockResources_fontSetScratch(scratch, sizeof scratch);
        assert(rasterizer->begin("A", 1, 30, &context) == 0);
        assert(FM_StockResources_fontRasterizeRun("A", 1, 30, &run) == X70_GLYPHS_BUSY);
        assert(rasterizer->end(context) == 0);
        assert(memcmp(&current, &stock, sizeof stock) == 0);
    }
    return 0;
}
