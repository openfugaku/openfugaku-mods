#include "native_font.h"
#include "x70_glyphs.h"
#include "utest.h"
#include <string.h>
#include <stdlib.h>

#ifdef FM_GLYPH_BUFFERS_IN_POOL
static int pool_unavailable;
void *FM_graphics_pool_data(unsigned int bytes)
{
    return pool_unavailable ? 0 : calloc(1, bytes);
}
#endif

/* The host has no stock artwork: every code point comes from the font. Mach-O
 * links no undefined weak symbol, so the host check defines it. */
int x70_glyphs_artwork(unsigned int code, unsigned int size,
                       struct x70_glyph_bitmap **glyph)
{ (void)code; (void)size; (void)glyph; return 0; }

static struct x70_glyphs atlas;
static unsigned int handle[4] = {0, 0, 0, 4};
void *volatile focal_font_active_handle = handle;
unsigned char focal_font_colors[12];
static struct FM_XppFontConfiguration configuration, original;
static unsigned int configure_calls, raster_calls;
static int fail_configure, fail_raster, corrupt_guard, oversized, changed_handle, tall;
static unsigned short raster_text[3];

static void colors_from_configuration(void)
{
    const unsigned char *c = (const unsigned char *)configuration.colors;
    memcpy(focal_font_colors, c + (configuration.mode ? 8 : 0), 4);
    if (configuration.mode) memcpy(focal_font_colors + 4, c, 4);
    else memset(focal_font_colors + 4, 0, 4);
    memcpy(focal_font_colors + 8, c + 4, 4);
}

int overlay_font_object_get_option(void *font, unsigned int key)
{
    (void)font;
    switch (key) {
    case 1: return configuration.width;
    case 2: return configuration.height;
    case 3: return configuration.background_style;
    case 4: return configuration.italic;
    case 5: return configuration.underline;
    case 20: return configuration.mode;
    case 21: return configuration.advance;
    case 23: return configuration.underline_position;
    case 24: return configuration.underline_width;
    case 47: return configuration.format;
    case 40: return 1;
    case 42: return 0x200e;
    default: return -1;
    }
}

int ov48b_configure_font(const struct FM_XppFontConfiguration *c)
{
    ++configure_calls;
    configuration = *c;
    colors_from_configuration();
    /* A partial native failure must still be followed by restoration. */
    if (fail_configure) { fail_configure = 0; return 0; }
    return 1;
}

int ov48b_get_text_metrics(const unsigned short *text, unsigned int *metrics)
{
    metrics[0] = oversized ? X70_GLYPHS_PAGE - 1 : text[0] == 'n' ? 6 : 3;
    metrics[1] = 2;
    metrics[2] = 0;
    if (tall) { metrics[0] = 10; metrics[1] = 24; }
    return 1;
}

int focal_font_rasterize(const unsigned short *text, struct FM_XppFontRequest *request,
                         unsigned int mode)
{
    static const unsigned char coverage[] = {0, 15, 255, 127, 255, 0};
    unsigned char *pixels = request->pixels;
    (void)mode;
    ++raster_calls;
    memcpy(raster_text, text, sizeof raster_text);
    if (fail_raster) return 0;
    if (tall) {
        /* A letter with ink on rows 4 to 19 of a 24-row line. */
        for (unsigned int i = 0; i < 240; ++i) {
            pixels[i * 4] = 255;
            pixels[i * 4 + 1] = pixels[i * 4 + 2] = pixels[i * 4 + 3] = i / 10 >= 4 && i / 10 < 20 ? 255 : 0;
        }
        return 1;
    }
    for (unsigned int i = 0; i < sizeof coverage; ++i) {
        pixels[i * 4] = 255;
        pixels[i * 4 + 1] = pixels[i * 4 + 2] = pixels[i * 4 + 3] = coverage[i];
    }
    if (corrupt_guard) pixels[request->capacity] = 0;
    if (changed_handle) focal_font_active_handle = 0;
    return 1;
}

static void setup(void)
{
    memset(&atlas, 0, sizeof atlas);
    x70_glyphs_init_deferred(&atlas, X70_STOCK_FONT_TRACKING);
    configuration = (struct FM_XppFontConfiguration){0};
    configuration.width = configuration.height = 24;
    configuration.colors[0] = 0x12345678;
    configuration.colors[1] = 0x87654321;
    configuration.format = 2;
    original = configuration;
    colors_from_configuration();
    focal_font_active_handle = handle;
    handle[3] = 4;
    configure_calls = raster_calls = 0;
    fail_configure = fail_raster = corrupt_guard = oversized = changed_handle = tall = 0;
}

#ifdef FM_GLYPH_BUFFERS_IN_POOL
UTEST(raster, a_first_batch_without_the_pool_answers_retry_and_a_later_call_rasterizes)
{
    setup();
    pool_unavailable = 1;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), X70_GLYPHS_BUSY);
    ASSERT_EQ(atlas.count, 0u);
    ASSERT_EQ(configure_calls, 0u);
    pool_unavailable = 0;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), 0);
    ASSERT_EQ(atlas.count, 1u);
}
#endif

UTEST(raster, alpha_cache_space_and_supplementary_codepoint)
{
    setup();
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "AA", 2, X70_GLYPH_SIZE(24, 18)), 0);
    ASSERT_EQ(atlas.count, 1u); ASSERT_EQ(raster_calls, 1u);
    ASSERT_EQ(configure_calls, 2u);
    ASSERT_EQ(memcmp(&configuration, &original, sizeof original), 0);
    const struct x70_glyph *a = x70_glyphs_find(&atlas, 'A', X70_GLYPH_SIZE(24, 18));
    ASSERT_TRUE(a != 0); ASSERT_EQ(a->w, 3); ASSERT_EQ(a->h, 2);
    ASSERT_EQ((unsigned int)a->advance, 3u * X70_GLYPH_SUBPIXEL);
    ASSERT_EQ(atlas.pages[a->page][a->y * X70_GLYPHS_PAGE + a->x + 1], 15);
    ASSERT_EQ(atlas.pages[a->page][(a->y + 1) * X70_GLYPHS_PAGE + a->x], 127);
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, X70_GLYPH_SIZE(24, 18)), 0);
    ASSERT_EQ(raster_calls, 1u); ASSERT_EQ(configure_calls, 2u);
    ASSERT_EQ(x70_glyphs_ensure(&atlas, " ", 1, 24), 0);
    const struct x70_glyph *space = x70_glyphs_find(&atlas, ' ', 24);
    ASSERT_TRUE(space != 0); ASSERT_EQ(space->w, 0);
    ASSERT_EQ((unsigned int)space->advance, 3u * X70_GLYPH_SUBPIXEL);
    ASSERT_EQ(raster_calls, 1u);
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "\xf0\x9f\x98\x80", 4, 24), 0);
    ASSERT_EQ(raster_text[0], 0xd83d); ASSERT_EQ(raster_text[1], 0xde00);
    ASSERT_EQ(raster_text[2], 0);
}

UTEST(raster, refusals_and_native_failures_restore_configuration)
{
    setup();
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 101), -1);
    ASSERT_EQ(configure_calls, 0u);
    handle[3] = 1;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), -1);
    ASSERT_EQ(configure_calls, 0u);
    handle[3] = 4;
    fail_configure = 1;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), -1);
    ASSERT_EQ(memcmp(&configuration, &original, sizeof original), 0);
    ASSERT_EQ(configure_calls, 2u);
    fail_raster = 1;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), -1);
    ASSERT_EQ(memcmp(&configuration, &original, sizeof original), 0);
    ASSERT_EQ(atlas.count, 0u);
    fail_raster = 0; corrupt_guard = 1;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), -1);
    ASSERT_EQ(memcmp(&configuration, &original, sizeof original), 0);
    ASSERT_EQ(atlas.count, 0u);
    corrupt_guard = 0; oversized = 1;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), -1);
    ASSERT_EQ(memcmp(&configuration, &original, sizeof original), 0);
    ASSERT_EQ(atlas.count, 0u);
}

UTEST(raster, atlas_reader_contention_and_owner_change)
{
    setup();
    ASSERT_TRUE(x70_glyphs_read_begin(&atlas));
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), X70_GLYPHS_BUSY);
    ASSERT_EQ(memcmp(&configuration, &original, sizeof original), 0);
    ASSERT_EQ(atlas.count, 0u);
    x70_glyphs_read_end(&atlas);
    changed_handle = 1;
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), -1);
    /* Refuse to restore old settings onto a newly selected handle. */
    ASSERT_EQ(configure_calls, 3u);
    ASSERT_EQ(atlas.count, 0u);
}

UTEST(raster, restores_edge_mode_and_underline_configuration)
{
    setup();
    configuration.mode = 1; configuration.advance = 2;
    configuration.colors[2] = 0xabcdef01;
    configuration.italic = configuration.underline = 1;
    configuration.underline_position = 3; configuration.underline_width = 1;
    original = configuration;
    colors_from_configuration();
    unsigned char colors[12];
    memcpy(colors, focal_font_colors, sizeof colors);
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), 0);
    ASSERT_EQ(memcmp(&configuration, &original, sizeof original), 0);
    ASSERT_EQ(memcmp(colors, focal_font_colors, sizeof colors), 0);
}

UTEST(raster, rating_stars_use_the_stock_artwork_glyphs)
{
    setup();
    /* U+2605/U+2606 are blank spacers in the English stock font; the page's
     * rating text must reach stock as its star artwork glyphs U+F112/U+F114. */
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "\xe2\x98\x85", 3, 24), 0);
    ASSERT_EQ(raster_calls, 1u);
    ASSERT_EQ(raster_text[0], 0xf112); ASSERT_EQ(raster_text[1], 0);
    ASSERT_TRUE(x70_glyphs_find(&atlas, 0x2605, 24) != 0);
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "\xe2\x98\x86", 3, 24), 0);
    ASSERT_EQ(raster_calls, 2u);
    ASSERT_EQ(raster_text[0], 0xf114); ASSERT_EQ(raster_text[1], 0);
    ASSERT_TRUE(x70_glyphs_find(&atlas, 0x2606, 24) != 0);
    /* Any other code point is unchanged. */
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "A", 1, 24), 0);
    ASSERT_EQ(raster_text[0], 'A');
}

UTEST(raster, empty_value_dash_uses_the_fonts_hyphen)
{
    setup();
    /* U+2014 is absent from the English stock font (no ink, no failure); the
     * playback page writes it for an empty value, so draw the hyphen. */
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "\xe2\x80\x94", 3, 24), 0);
    ASSERT_EQ(raster_calls, 1u);
    ASSERT_EQ(raster_text[0], 0x2d); ASSERT_EQ(raster_text[1], 0);
    ASSERT_TRUE(x70_glyphs_find(&atlas, 0x2014, 24) != 0);
    /* The ASCII hyphen itself is unchanged. */
    ASSERT_EQ(x70_glyphs_ensure(&atlas, "-", 1, 24), 0);
    ASSERT_EQ(raster_text[0], 0x2d);
}

static unsigned int cover(const struct x70_glyph *g, unsigned int x, unsigned int y)
{ return atlas.pages[g->page][(g->y + y) * X70_GLYPHS_PAGE + g->x + x]; }

UTEST(raster, symbols_the_font_lacks_are_drawn_on_the_capital_rows)
{
    setup();
    tall = 1;
    const char *const text = "\xe2\x96\xb2\xe2\x96\xbc\xe2\x97\x80\xe2\x96\xb6\xe2\x97\x86\xe2\x80\xa6";
    ASSERT_EQ(x70_glyphs_ensure(&atlas, text, 18, 24), 0);
    ASSERT_EQ(raster_text[0], 'H');
    const unsigned int codes[] = {0x25b2, 0x25bc, 0x25c0, 0x25b6, 0x25c6};
    for (unsigned int i = 0; i < 5; ++i) {
        const struct x70_glyph *g = x70_glyphs_find(&atlas, codes[i], 24);
        ASSERT_TRUE(g != 0);
        /* 14 pixels of ink on the 16 capital rows, 3 pixels of margin. */
        ASSERT_EQ(g->w, 20); ASSERT_EQ(g->h, 24); ASSERT_TRUE(g->advance == 20 * X70_GLYPH_SUBPIXEL);
        ASSERT_EQ(cover(g, 10, 12), 255u);
        for (unsigned int x = 0; x < 20; ++x) {
            ASSERT_EQ(cover(g, x, 4), 0u); ASSERT_EQ(cover(g, x, 19), 0u);
        }
    }
    const struct x70_glyph *up = x70_glyphs_find(&atlas, 0x25b2, 24);
    const struct x70_glyph *down = x70_glyphs_find(&atlas, 0x25bc, 24);
    const struct x70_glyph *left = x70_glyphs_find(&atlas, 0x25c0, 24);
    const struct x70_glyph *right = x70_glyphs_find(&atlas, 0x25b6, 24);
    ASSERT_EQ(cover(up, 4, 6), 0u);
    ASSERT_GT(cover(up, 4, 18), 128u);
    for (unsigned int y = 0; y < 24; ++y)
        for (unsigned int x = 0; x < 20; ++x) {
            ASSERT_EQ(cover(up, x, y), cover(up, 19 - x, y));
            ASSERT_EQ(cover(up, x, y), cover(down, x, 23 - y));
            ASSERT_EQ(cover(left, x, y), cover(right, 19 - x, y));
        }
    const struct x70_glyph *dots = x70_glyphs_find(&atlas, 0x2026, 24);
    ASSERT_TRUE(dots != 0);
    unsigned int ink = 0;
    for (unsigned int x = 0; x < dots->w; ++x) {
        ASSERT_EQ(cover(dots, x, 17), 0u);
        ink += cover(dots, x, 19) == 255u;
    }
    ASSERT_EQ(ink, 6u);
}

UTEST_MAIN()
