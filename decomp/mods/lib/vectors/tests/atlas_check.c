#include "x70_vectors.h"
#include "../atlas_copy.h"
#include "utest.h"

#define CHECK(condition) EXPECT_TRUE(condition)

int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width)
{ *width = id == 1 ? 473 : 32; return 0; }
int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                           unsigned int canvas_width, unsigned int canvas_height,
                           unsigned int *left, unsigned int *top,
                           unsigned int *right, unsigned int *bottom)
{
    (void)id; (void)height; (void)canvas_width; (void)canvas_height;
    (void)left; (void)top; (void)right; (void)bottom;
    return -1;
}
int x70_vectors_stock_draw(const struct x70_vector *entries, unsigned int count, unsigned int page)
{ return 0; }
int x70_vectors_render_with(struct x70_vectors *vectors, const struct x70_vector *entries,
                             unsigned int count, x70_vectors_draw_fn draw)
{ return draw(entries, count, entries[0].page); }
static unsigned int shadow_renders;
int x70_vectors_render_shadow_with(struct x70_vectors *vectors, const struct x70_vector *entries,
                                    unsigned int count, x70_vectors_draw_fn draw)
{ ++shadow_renders; return 0; }
void x70_vectors_render_destroy(struct x70_vectors *vectors) {}

UTEST(vectors, artwork_and_native_atlas)
{
    struct x70_vectors vectors;
    unsigned int id = 1;
    CHECK(x70_vectors_rasterized() == 0);
    x70_vectors_init(&vectors, X70_VECTORS_ARTWORK_PAGE, X70_VECTORS_RGBA8);
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 408));
    CHECK(x70_vectors_rasterized() == 1);
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 408));
    CHECK(x70_vectors_rasterized() == 1);
    CHECK(vectors.entries[0].w == 473 && vectors.entries[0].h == 408);
    id = 2;
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 32));
    CHECK(vectors.entries[1].x == 476 && vectors.entries[1].page == 0);
    id = 3;
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 32));
    CHECK(vectors.entries[2].y == 411 && vectors.entries[2].page == 0);
    CHECK(vectors.count == 3);
    x70_vectors_init(&vectors, X70_VECTORS_NATIVE_PAGE, X70_VECTORS_RGBA8);
    CHECK(x70_vectors_rasterized() == 3);
    id = 1;
    CHECK(x70_vectors_ensure(&vectors, &id, 1, 408) < 0 && !vectors.count);
    CHECK(x70_vectors_rasterized() == 3);
    id = 2;
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 32));
    CHECK(vectors.entries[0].w == 32 && vectors.page_size == 128);
    unsigned int shadow = x70_vectors_shadow_id(2, 3);
    CHECK(shadow && shadow == x70_vectors_shadow_id(2, 3));
    CHECK(x70_vectors_shadow_source(shadow) == 2 && x70_vectors_shadow_padding(shadow) == 13);
    CHECK(!x70_vectors_shadow_id(shadow, 3) && !x70_vectors_shadow_id(2, 0));
    CHECK(x70_vectors_shadow_id(2, 4) != shadow);
    CHECK(!x70_vectors_ensure_shadow_with(&vectors, &shadow, 1, 58,
                                           x70_vectors_measure, x70_vectors_stock_draw));
    const struct x70_vector *blurred = x70_vectors_find(&vectors, shadow, 58);
    CHECK(blurred && blurred->height == 58 && blurred->w == 29 && blurred->h == 29 && shadow_renders == 1);
    unsigned int rasterized = x70_vectors_rasterized();
    CHECK(!x70_vectors_ensure_shadow_with(&vectors, &shadow, 1, 58,
                                           x70_vectors_measure, x70_vectors_stock_draw));
    CHECK(shadow_renders == 1 && x70_vectors_find(&vectors, 2, 32));
    CHECK(x70_vectors_rasterized() == rasterized);
    unsigned int tight = x70_vectors_shadow_id(2, 1.5f);
    CHECK(tight && tight != shadow && x70_vectors_shadow_radius(tight) == 1.5f);
    CHECK(x70_vectors_shadow_padding(tight) == 7);
    CHECK(!x70_vectors_ensure_shadow_with(&vectors, &tight, 1, 46,
                                           x70_vectors_measure, x70_vectors_stock_draw));
    CHECK(x70_vectors_find(&vectors, tight, 46)->w == 23 && shadow_renders == 2);
    CHECK(x70_vectors_rasterized() == rasterized + 1u);
    CHECK(!x70_vectors_ensure_shadow_with(&vectors, &tight, 1, 46,
                                           x70_vectors_measure, x70_vectors_stock_draw));
    CHECK(shadow_renders == 2);
    x70_vectors_init(&vectors, X70_VECTORS_ARTWORK_PAGE, X70_VECTORS_RGBA8);
    shadow = x70_vectors_shadow_id(1, 3);
    CHECK(x70_vectors_ensure_shadow_with(&vectors, &shadow, 1, 26,
                                           x70_vectors_measure, x70_vectors_stock_draw) < 0);
    CHECK(!vectors.count);
    CHECK(!x70_vectors_ensure_shadow_with(&vectors, &shadow, 1, 434,
                                           x70_vectors_measure, x70_vectors_stock_draw));
    blurred = x70_vectors_find(&vectors, shadow, 434);
    CHECK(blurred && blurred->height == 434 && blurred->w == 250 && blurred->h == 217);

    x70_vectors_init(&vectors, X70_VECTORS_ARTWORK_PAGE, X70_VECTORS_RGBA4);
    CHECK(!x70_vectors_set_page_limit(&vectors, 3));
    id = 1;
    for (unsigned int marker = 0; marker < 3; ++marker)
        CHECK(!x70_vectors_ensure(&vectors, &id, 1, 408 + marker));
    CHECK(vectors.page == 2 && vectors.count == 3);
    CHECK(x70_vectors_ensure(&vectors, &id, 1, 411) < 0);
    CHECK(vectors.page == 2 && vectors.count == 3);
    CHECK(x70_vectors_set_page_limit(&vectors, 4) < 0);
    x70_vectors_reset(&vectors);
    CHECK(vectors.page_limit == 3);

}

static struct { unsigned int x, y, w, h; } regions[5];
static unsigned int copies;

static void record_copy(unsigned int x, unsigned int y, unsigned int w, unsigned int h)
{
    if (copies < 5) {
        regions[copies].x = x;
        regions[copies].y = y;
        regions[copies].w = w;
        regions[copies].h = h;
    }
    ++copies;
}

UTEST(vectors, tiled_artwork_copy)
{
    /* The 338x300 WB grid plus its filtering gutter, at every tile offset. */
    for (unsigned int x = 0; x < 8; ++x) for (unsigned int y = 0; y < 8; ++y) {
        unsigned int area = 0;
        copies = 0;
        copy_atlas_cell(x, y, 340, 302, record_copy);
        ASSERT_TRUE(copies && copies <= 5);
        CHECK(!((regions[0].x | regions[0].y | regions[0].w | regions[0].h) & 7));
        CHECK(regions[0].w >= 328 && regions[0].h >= 288);
        for (unsigned int i = 0; i < copies; ++i) {
            unsigned int left = regions[i].x, bottom = regions[i].y;
            unsigned int right = left + regions[i].w, top = bottom + regions[i].h;
            CHECK(left >= x && bottom >= y && right <= x + 340 && top <= y + 302);
            CHECK(right > left && top > bottom);
            for (unsigned int j = 0; j < i; ++j)
                CHECK(right <= regions[j].x || top <= regions[j].y ||
                      left >= regions[j].x + regions[j].w || bottom >= regions[j].y + regions[j].h);
            area += regions[i].w * regions[i].h;
        }
        CHECK(area == 340 * 302);
    }
    copies = 0;
    copy_atlas_cell(11, 19, 34, 34, record_copy);
    CHECK(copies == 1 && regions[0].w == 34 && regions[0].h == 34);
}

/* An alias provider that answers an id with other data (a FILM ICONS pack)
 * announces it: the cached cell is never looked up again, and the id is
 * rasterized from the new data at the next frame or ensure. */
UTEST(vectors, changed_artwork_is_rasterized_again)
{
    struct x70_vectors vectors;
    unsigned int id = 2, rasterized;
    x70_vectors_init(&vectors, X70_VECTORS_NATIVE_PAGE, X70_VECTORS_RGBA8);
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 32));
    rasterized = x70_vectors_rasterized();
    x70_vectors_frame(&vectors);
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 32));
    CHECK(x70_vectors_rasterized() == rasterized && vectors.count == 1);

    const unsigned int revision = FM_Vectors_artworkRevision();
    FM_Vectors_artworkChanged();
    CHECK(FM_Vectors_artworkRevision() != revision);
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 32));
    CHECK(x70_vectors_rasterized() == rasterized + 1u && vectors.count == 1);

    FM_Vectors_artworkChanged();
    const unsigned int generation = vectors.generation;
    x70_vectors_frame(&vectors);
    CHECK(!vectors.count && !x70_vectors_find(&vectors, id, 32));
    CHECK(vectors.generation != generation);
    CHECK(!x70_vectors_ensure(&vectors, &id, 1, 32));
    CHECK(x70_vectors_rasterized() == rasterized + 2u && vectors.count == 1);
}

UTEST_MAIN()
