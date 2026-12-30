/* Who owns the raster scratch, over the real rasterizer and glyph cache.
 *
 * Focal lends its arena's scratch once (lib/focal-host/exr2/arena.c). The
 * rasterizer used to give it to spare memory after the first text and reserve
 * its own for every later one, so with spare memory full the menu's text was
 * refused and its frames never finished. Spare memory here is full unless a
 * test says otherwise. */
#include "utest.h"
#include "api.h"
#include "ui/render/ov48b_state.h"
#include "graphics/fonts/font_objects.h"
#include "x70_glyphs.h"
#include "x70_spare_memory.h"

#include <string.h>

#define SESSIONS 500u
#define SIZE 24u

struct ov48b_font_engine ov48b_font_engine;
static unsigned char ink[4] = {15, 15, 15, 15};
static struct list2_019a drawn = {2, 2, 2, 8, ink};
static int configure_works;

int overlay_font_object_get_option(struct obj_019a *object, int key)
{
    (void)object;
    (void)key;
    return 0;
}
int ov48b_configure_font(const struct ov48b_text_configuration *configuration)
{
    (void)configuration;
    return configure_works;
}
int ov48b_get_text_metrics(const unsigned short *text, struct ov48b_text_metrics *metrics)
{
    (void)text;
    metrics->width = metrics->height = 8;
    return 1;
}
int overlay_font_prepare_bitmap(struct obj_019a *object, const unsigned short *text, int units,
                                int mode, struct list2_019a **bitmap, int a, int b, int c, int d,
                                int e)
{
    (void)object, (void)text, (void)units, (void)mode;
    (void)a, (void)b, (void)c, (void)d, (void)e;
    *bitmap = &drawn;
    return 0;
}

static unsigned char lent[X70_GLYPHS_SCRATCH_BYTES], spare[X70_GLYPHS_SCRATCH_BYTES];
static int spare_free;
static unsigned int reserved, released, foreign_releases;

void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    (void)alignment;
    if (!spare_free || bytes > sizeof spare) return 0;
    spare_free = 0;
    ++reserved;
    return spare;
}
/* The planned scratch comes from the same full or empty spare memory. */
void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view)
{
    (void)places; (void)count; (void)view;
    return x70_spare_memory_reserve(bytes, alignment);
}

void x70_spare_memory_release(void *storage)
{
    if (!storage) return;
    if (storage != spare) {
        ++foreign_releases;
        return;
    }
    spare_free = 1;
    ++released;
}

static struct x70_glyphs cache;

static void start(unsigned char *scratch, int memory_free)
{
    ov48b_font_engine = (struct ov48b_font_engine){.handle = 1};
    configure_works = 1;
    spare_free = memory_free;
    reserved = released = foreign_releases = 0;
    x70_glyphs_setScratch(scratch);
    x70_glyphs_init(&cache, X70_STOCK_FONT_TRACKING);
}

static int has_ink(unsigned int code)
{
    const struct x70_glyph *glyph = x70_glyphs_find(&cache, code, SIZE);
    return glyph && glyph->w == 2 && glyph->h == 2 &&
        cache.pages[glyph->page][glyph->y * X70_GLYPHS_PAGE + glyph->x] == 255;
}

UTEST(scratch, lent_scratch_draws_every_text_with_spare_memory_full)
{
    static const char text[] = "MENU";
    unsigned int session, i, refused = 0, code = 0;
    start(lent, 0);
    for (session = 0; session < SESSIONS; ++session) {
        x70_glyphs_init(&cache, X70_STOCK_FONT_TRACKING);
        ASSERT_EQ(0, x70_glyphs_ensure_or_empty(&cache, text, 4, SIZE, &refused, &code, 0));
        for (i = 0; i < 4; ++i) ASSERT_TRUE(has_ink((unsigned char)text[i]));
        ASSERT_EQ(0u, refused);
        ASSERT_EQ(0u, foreign_releases);
    }
    ASSERT_EQ(0u, reserved);
}

/* A text the font engine cannot begin ends its request early. */
UTEST(scratch, lent_scratch_survives_a_failed_begin)
{
    start(lent, 0);
    configure_works = 0;
    ASSERT_EQ(-1, x70_glyphs_ensure(&cache, "A", 1, SIZE));
    configure_works = 1;
    ASSERT_EQ(0, x70_glyphs_ensure(&cache, "A", 1, SIZE));
    ASSERT_TRUE(has_ink('A'));
    ASSERT_EQ(0u, foreign_releases);
}

UTEST(scratch, without_a_lent_scratch_each_request_returns_its_own)
{
    unsigned int session;
    start(0, 1);
    for (session = 0; session < SESSIONS; ++session) {
        x70_glyphs_init(&cache, X70_STOCK_FONT_TRACKING);
        ASSERT_EQ(0, x70_glyphs_ensure(&cache, "A", 1, SIZE));
        ASSERT_TRUE(spare_free);
    }
    ASSERT_EQ(SESSIONS, reserved);
    ASSERT_EQ(SESSIONS, released);
}

/* However many glyphs are refused, none stays missing: a frame holds for a
 * missing glyph, and draws an empty one. */
UTEST(scratch, refused_glyphs_are_empty_cells_and_are_counted)
{
    char text[64];
    unsigned int i, refused = 0, code = 0;
    start(0, 0);
    for (i = 0; i < sizeof text; ++i) text[i] = (char)('!' + i);
    ASSERT_EQ(0, x70_glyphs_ensure_or_empty(&cache, text, sizeof text, SIZE, &refused, &code, 0));
    for (i = 0; i < sizeof text; ++i) {
        const struct x70_glyph *glyph = x70_glyphs_find(&cache, (unsigned char)text[i], SIZE);
        ASSERT_TRUE(glyph != 0);
        ASSERT_EQ(0, glyph->w);
    }
    ASSERT_EQ((unsigned int)sizeof text, refused);
    ASSERT_EQ((unsigned int)text[sizeof text - 1], code);
}

/* A frame reading the atlas is a retry, not a refusal. */
UTEST(scratch, a_refusal_under_a_reader_is_tried_again)
{
    unsigned int refused = 0, code = 0;
    start(0, 0);
    ASSERT_TRUE(x70_glyphs_read_begin(&cache));
    ASSERT_EQ(X70_GLYPHS_BUSY,
              x70_glyphs_ensure_or_empty(&cache, "A", 1, SIZE, &refused, &code, 0));
    x70_glyphs_read_end(&cache);
    ASSERT_EQ(0u, refused);
    ASSERT_EQ(0, x70_glyphs_ensure_or_empty(&cache, "A", 1, SIZE, &refused, &code, 0));
    ASSERT_EQ(1u, refused);
}

/* A held frame's glyphs in a cache whose every page the latest frame drew:
 * only emptying it makes room, a refused glyph's empty cell included, and the
 * cache is emptied once until the owner's next whole frame. */
UTEST(scratch, a_refused_glyph_empties_a_full_cache_for_a_held_frame)
{
    unsigned int code, refused = 0, refused_code = 0, cleared = 0;
    start(0, 0);
    for (code = 0x100; code < 0x100 + X70_GLYPHS_MAX; ++code)
        ASSERT_EQ(0, x70_glyphs_insert(&cache, code, SIZE, 0, 0, 0, 0, 0, 0));
    x70_glyphs_frame_begin(&cache);
    x70_glyphs_mark_pages(&cache, ~0u);
    x70_glyphs_read_end(&cache);
    x70_glyphs_frame_end(&cache);

    ASSERT_EQ(X70_GLYPHS_FULL,
              x70_glyphs_ensure_or_empty(&cache, "AB", 2, SIZE, &refused, &refused_code, 0));
    ASSERT_EQ(0u, refused);
    ASSERT_EQ(0, x70_glyphs_ensure_or_empty(&cache, "AB", 2, SIZE, &refused, &refused_code, &cleared));
    ASSERT_EQ(1u, cleared);
    ASSERT_EQ(2u, refused);
    ASSERT_EQ(2u, cache.count);
    ASSERT_TRUE(x70_glyphs_find(&cache, 'A', SIZE) && x70_glyphs_find(&cache, 'B', SIZE));

    for (code = 0x100; cache.count < X70_GLYPHS_MAX; ++code)
        ASSERT_EQ(0, x70_glyphs_insert(&cache, code, SIZE, 0, 0, 0, 0, 0, 0));
    x70_glyphs_frame_begin(&cache);
    x70_glyphs_mark_pages(&cache, ~0u);
    x70_glyphs_read_end(&cache);
    x70_glyphs_frame_end(&cache);
    ASSERT_EQ(X70_GLYPHS_FULL,
              x70_glyphs_ensure_or_empty(&cache, "C", 1, SIZE, &refused, &refused_code, &cleared));
    ASSERT_EQ(X70_GLYPHS_MAX, cache.count);
}

UTEST_MAIN()
