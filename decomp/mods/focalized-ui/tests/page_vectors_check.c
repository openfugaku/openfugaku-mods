#include "focal_page_vectors.h"
#include "graphics_budget.h"
#include "assets_x70_110.h"
#include "focal_layer_gl.h"
#include "x70_icons.h"
#include <assert.h>
#include <string.h>

#include "utest.h"

static int *check_result;

static unsigned int draws, destroyed, measurements;
int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width)
{
    ++measurements;
    /* A stock bitmap the renderer cannot measure: GRID 24's. */
    if (id == 2661) return -1;
    /* Pages are sized by measured width: the stock square keys are square. */
    *width = (id >= 1000 && id < 10000) || Focalized_x70SquareKey(id) ? height :
        id == 100 ? 18 : id == 200 ? 200 : 473;
    return 0;
}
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
int x70_vectors_render_with(struct x70_vectors *v, const struct x70_vector *entries,
                             unsigned int count, x70_vectors_draw_fn draw)
{
    ++draws;
    v->surface = (void *)1;
    for (unsigned int i = 0; i < count; ++i) v->textures[entries[i].page] = entries[i].page + 1;
    return 0;
}
int x70_vectors_render_shadow_with(struct x70_vectors *v, const struct x70_vector *entries,
                                    unsigned int count, x70_vectors_draw_fn draw)
{ return x70_vectors_render_with(v, entries, count, draw); }
void x70_vectors_render_destroy(struct x70_vectors *v) { ++destroyed; }
/* No mod declarations here: only the stock square keys keep their colors. */
int Focalized_x70ColoredArtwork(unsigned int id, unsigned int paint_set)
{ (void)paint_set; return Focalized_x70SquareKey(id); }
int Focalized_x70EnsureVectors(struct x70_vectors *v, const struct Focal_VectorAsset *assets,
                              unsigned int count, unsigned int height)
{
    unsigned int ids[X70_VECTORS_MAX];
    if (count > X70_VECTORS_MAX) return -1;
    for (unsigned int i = 0; i < count; ++i) ids[i] = assets[i].id;
    return x70_vectors_ensure(v, ids, count, height);
}
static int icon_measure(unsigned int id, unsigned int height, unsigned int *width)
{ *width = height; return 0; }
int x70_icons_ensure(struct x70_vectors *v, const unsigned int *ids,
                      unsigned int count, unsigned int height)
{
    return x70_vectors_shadow_source(ids[0]) ?
        x70_vectors_ensure_shadow_with(v, ids, count, height, icon_measure, x70_vectors_stock_draw) :
        x70_vectors_ensure_with(v, ids, count, height, icon_measure, x70_vectors_stock_draw);
}

/* As Focalized UI's artwork: owned icons through lib/icons. */
static int ensure_artwork(struct x70_vectors *v, const struct Focal_VectorAsset *assets,
                          unsigned int count, unsigned int height)
{
    unsigned int ids[X70_VECTORS_MAX];
    unsigned int source = x70_vectors_shadow_source(assets[0].id);
    unsigned int id = source ? source : assets[0].id;
    if (count > X70_VECTORS_MAX) return -1;
    for (unsigned int i = 0; i < count; ++i) ids[i] = assets[i].id;
    return id >> 24 == 0xfeu || x70_icons_outline_source(id) ?
        x70_icons_ensure(v, ids, count, height) :
        Focalized_x70EnsureVectors(v, assets, count, height);
}
static const struct Focal_Artwork artwork = {
    ensure_artwork, Focalized_x70ColoredArtwork, FOCALIZED_ARTWORK_BUDGET_BYTES};
const struct x70_glyph *x70_glyphs_find(const struct x70_glyphs *g, unsigned int code, unsigned int size)
{ return 0; }
unsigned int x70_utf8_next(const char **text, const char *end) { *text = end; return 0; }
int x70_glyphs_advance(const struct x70_glyphs *g, const struct x70_glyph *glyph, int tracking) { return 0; }
int x70_glyphs_measure(const struct x70_glyphs *g, const char *text,
                       unsigned int length, unsigned int size, int tracking) { return 0; }

static struct Focal_LayerGL batch;
static struct Focal_VectorDescriptors descriptors;
static void collect_vectors(const struct Focal_LayerTree *tree)
{
    int *utest_result = check_result;
    ASSERT_TRUE(Focal_collectRetainedVectors(&descriptors.retained, tree, 1.0f, 1.0f) >= 0);
    Focal_vectorListBegin(&descriptors.visible);
    ASSERT_TRUE(!Focal_LayerGL_build(&batch, tree, 720, 480, 0, 0));
    for (unsigned int i = 0; i < batch.image_count; ++i)
        ASSERT_TRUE(!Focal_vectorListAdd(&descriptors.visible, batch.images[i].id,
                                         batch.images[i].height, batch.images[i].width,
                                         batch.images[i].paint_set));
}
static const struct Focal_VectorDescriptors *snapshot(const struct Focal_LayerTree *tree)
{
    collect_vectors(tree);
    return &descriptors;
}
UTEST(page_vectors, cache_lifetime_and_mixed_atlas_batch)
{
    check_result = utest_result;
    Focal_LayerGL_init(&batch);
    /* Small two-color stock keys must bypass the resident alpha atlas. */
    ASSERT_TRUE(Focal_vectorPageSize(&artwork, &(struct Focal_VectorAsset){.id = 0xff00003au, .size = 26}) == 256);
    ASSERT_TRUE(Focal_vectorPageSize(&artwork, &(struct Focal_VectorAsset){.id = 0xff00003bu, .size = 26}) == 256);
    ASSERT_TRUE(Focal_vectorPageSize(&artwork, &(struct Focal_VectorAsset){.id = 0xff00003cu, .size = 26}) == 256);
    ASSERT_TRUE(Focal_vectorPageSize(&artwork, &(struct Focal_VectorAsset){.id = 0xff000042u, .size = 26}) == 256);
    ASSERT_TRUE(Focal_vectorPageSize(&artwork, &(struct Focal_VectorAsset){.id = 0xff000043u, .size = 26}) == 256);
    ASSERT_TRUE(Focal_vectorPageSize(&artwork, &(struct Focal_VectorAsset){.id = 0xff000044u, .size = 26}) == 256);
    struct Focal_PageVectors page = {0};
    struct x70_vectors icons;
    struct Focal_DLItem items[16] = {
        {.op = FOCAL_DL_IMAGE, .arg = 1, .w = 473 * 8, .h = 408 * 8},
        {.op = FOCAL_DL_IMAGE, .arg = 2, .w = 473 * 8, .h = 408 * 8},
        {.op = FOCAL_DL_IMAGE, .arg = 100, .w = 18 * 8, .h = 18 * 8}};
    struct Focal_DLArena arena = {.items = items};
    struct Focal_Layer layers[2] = {{.model = {.id = 1, .parent = FOCAL_LAYER_NONE,
        .first_child = FOCAL_LAYER_NONE, .next_sibling = FOCAL_LAYER_NONE,
        .scale_x = 1, .scale_y = 1, .opacity = 1, .width = 720, .height = 480},
        .draw = {.map_state = FOCAL_LAYER_MAP_STALE}}};
    struct Focal_LayerTree tree = {.layers = layers, .capacity = 2, .count = 1, .arena = &arena};
    x70_vectors_init(&icons, 128, X70_VECTORS_RGBA8);
    unsigned int id = 100;
    ASSERT_TRUE(!x70_vectors_ensure(&icons, &id, 1, 18));
    draws = measurements = 0;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(!page.cache.page_size && !draws && !destroyed);
    layers[0].model.content.count = 3;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(page.cache.page_size == 512 && page.cache.format == X70_VECTORS_RGBA4);
    ASSERT_TRUE(page.cache.page_limit == 3);
    /* Both missing images rasterize in one batch: one draw. */
    ASSERT_TRUE(page.cache.count == 2 && page.cache.page == 1 && draws == 1);
    unsigned int measured = measurements;
    for (unsigned int frame = 0; frame < 120; ++frame)
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0) && draws == 1);
    ASSERT_TRUE(measurements == measured);
    struct x70_vector_atlases atlases = {{&icons, &page.cache}};
    Focal_LayerGL_init(&batch);
    ASSERT_TRUE(!Focal_LayerGL_build(&batch, &tree, 720, 480, 0, &atlases));
    ASSERT_TRUE(batch.span_count == 3);
    ASSERT_TRUE(batch.spans[0].texture == FOCAL_LAYER_GL_VECTOR_TEXTURE + X70_VECTORS_PAGES);
    ASSERT_TRUE(batch.spans[1].texture == FOCAL_LAYER_GL_VECTOR_TEXTURE + X70_VECTORS_PAGES + 1);
    ASSERT_TRUE(batch.spans[2].texture == FOCAL_LAYER_GL_VECTOR_TEXTURE);
    ASSERT_TRUE(batch.vertices[2].u == 474 && batch.vertices[2].v == 409);
    struct Focal_LayerGLVertex expected_vertices[12];
    memcpy(expected_vertices, batch.vertices, sizeof expected_vertices);
    /* Build before textures exist; preparing a copied descriptor list and
     * resolving UVs must not read the tree again. */
    ASSERT_TRUE(!Focal_LayerGL_build(&batch, &tree, 720, 480, 0, 0));
    ASSERT_TRUE(batch.image_count == 3);
    collect_vectors(&tree);
    unsigned int original_id = items[0].arg;
    items[0].arg = 99999;
    ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, &descriptors, X70_VECTORS_MAX));
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, &descriptors, &icons, 0));
    ASSERT_TRUE(!Focal_LayerGL_resolveImages(&batch, &atlases));
    ASSERT_TRUE(!memcmp(expected_vertices, batch.vertices, sizeof expected_vertices));
    ASSERT_TRUE(batch.spans[0].texture == FOCAL_LAYER_GL_VECTOR_TEXTURE + X70_VECTORS_PAGES);
    ASSERT_TRUE(batch.vertices[2].u == 474 && batch.vertices[2].v == 409);
    items[0].arg = original_id;
    /* Moving focus to another Fn marker renders that marker alone. The
     * camera and the marker just left stay cached within the page limit, so
     * moving back draws from the atlas; older markers give up their pages. */
    unsigned int previous = 2;
    for (id = 3; id < 11; ++id) {
        unsigned int rendered = draws;
        items[1].arg = id;
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        ASSERT_TRUE(draws == rendered + 1 && !destroyed);
        ASSERT_TRUE(x70_vectors_find(&page.cache, 1, 408) && x70_vectors_find(&page.cache, id, 408));
        ASSERT_TRUE(x70_vectors_find(&page.cache, previous, 408));
        ASSERT_TRUE(page.cache.page_limit == 3 && !page.cache.textures[3]);
        items[1].arg = previous;
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        items[1].arg = id;
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        ASSERT_TRUE(draws == rendered + 1);
        previous = id;
    }
    /* A popup over the Fn page adds two small key artworks: only they are
     * rendered, in one batch (focalized-ui/submenu_types/fn_setting rendered the
     * camera and the marker again on every Fn button's OK, about 130 ms each). */
    {
        unsigned int rendered = draws;
        items[2] = (struct Focal_DLItem){.op = FOCAL_DL_IMAGE, .arg = 0xff00003au, .w = 30 * 8, .h = 30 * 8};
        items[3] = items[2]; items[3].arg = 0xff00003bu;
        layers[0].model.content.count = 4;
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        ASSERT_TRUE(draws == rendered + 1 && page.cache.page_size == 512);
        layers[0].model.content.count = 2;
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        layers[0].model.content.count = 4;
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        ASSERT_TRUE(draws == rendered + 1 && !destroyed);
    }
    /* Fn's camera, optional conversion lens, and focused marker fit the
     * measured 2 MiB artwork budget, including the raster surface. */
    items[2] = items[0]; items[2].arg = X70_VECTOR_ID(0x38c);
    layers[0].model.content.count = 3;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(page.cache.page_limit == 3 && !page.cache.textures[3]);
    ASSERT_TRUE(x70_vectors_find(&page.cache, 1, 408) && x70_vectors_find(&page.cache, 10, 408) &&
           x70_vectors_find(&page.cache, X70_VECTOR_ID(0x38c), 408));
    items[3] = items[0]; items[3].arg = X70_VECTOR_ID(0x38b);
    layers[0].model.content.count = 4;
    ASSERT_TRUE(Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0) < 0);
    layers[0].model.content.count = 0;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(!page.cache.page_size && !page.cache.surface && !page.cache.textures[0]);
    ASSERT_TRUE(destroyed == 1 && icons.count == 1);
    items[0].arg = 200; items[0].w = 200 * 8; items[0].h = 100 * 8;
    layers[0].model.content.count = 1;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(page.cache.page_size == 256);
    layers[0].model.flags = FOCAL_LAYER_HIDDEN;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(!page.cache.page_size && destroyed == 2);
    layers[0].model.flags = 0;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    Focal_PageVectors_close(&page);
    Focal_PageVectors_close(&page);
    ASSERT_TRUE(destroyed == 3);
    unsigned int outline = x70_icons_outline_id(X70_ICON_POINTER, 12);
    items[0].arg = outline;
    items[0].w = items[0].h = 128 * 8;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(page.cache.page_size == 256 && page.cache.count == 1);
    ASSERT_TRUE(page.cache.entries[0].id == outline && page.cache.entries[0].w == 128);
    items[0].arg = x70_vectors_shadow_id(outline, 1.5f);
    items[0].w = items[0].h = 142 * 8;
    ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), X70_VECTORS_MAX));
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(!page.cache.page_size);
    const struct x70_vector *shadow = x70_vectors_find(&icons, items[0].arg, 142);
    ASSERT_TRUE(shadow && shadow->w == 71 && shadow->h == 71);
    Focal_PageVectors_close(&page);
    /* Camera build a966083bcd exhausted the resident atlas after browsing,
     * then failed opening BUTTON/DIAL > FUNCTION (Fn) SETTING with -113.
     * Use the production 64-entry / twelve 128px-page cache, never enlarged. */
    for (unsigned int size = 18; size <= 120; size += 102) {
        x70_vectors_reset(&icons);
        layers[0].model.content.count = 1;
        items[0].w = items[0].h = size * 8;
        unsigned int screens = size == 18 ? 192 : 168;
        for (unsigned int screen = 0; screen < screens; ++screen) {
            items[0].arg = 1000 + screen;
            ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), X70_VECTORS_MAX));
            ASSERT_TRUE(x70_vectors_find(&icons, items[0].arg, size));
            ASSERT_TRUE(icons.count <= X70_VECTORS_MAX && icons.page < X70_VECTORS_PAGES);
        }
        /* Browsing filled the atlas: a new icon evicts the least recently
         * used page instead of failing. */
        unsigned int fn_icon = 2000;
        ASSERT_TRUE(icons.evictions > 0);
        x70_vectors_frame(&icons);
        ASSERT_TRUE(!x70_vectors_ensure(&icons, &fn_icon, 1, 18));
        items[0] = (struct Focal_DLItem){.op = FOCAL_DL_IMAGE,
            .arg = X70_VECTOR_ID(0x38d), .w = 473 * 8, .h = 408 * 8};
        items[1] = items[0]; items[1].arg = X70_VECTOR_ID(0x390);
        for (unsigned int slot = 0; slot < 8; ++slot)
            items[slot + 2] = (struct Focal_DLItem){.op = FOCAL_DL_IMAGE,
                .arg = 2000 + slot, .w = 18 * 8, .h = 18 * 8};
        layers[0].model.content.count = 10;
        ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), X70_VECTORS_MAX));
        ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        for (unsigned int slot = 0; slot < 8; ++slot)
            ASSERT_TRUE(x70_vectors_find(&icons, 2000 + slot, 18));
        ASSERT_TRUE(page.cache.count == 2);
        unsigned int warmed = draws;
        for (unsigned int frame = 0; frame < 120; ++frame) {
            ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), X70_VECTORS_MAX));
            ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
        }
        ASSERT_TRUE(draws == warmed);
        Focal_PageVectors_close(&page);
    }
    /* A frame prepares at most its budget of missing icons; later frames
     * prepare the rest. */
    x70_vectors_reset(&icons);
    layers[0].model.content.count = 5;
    for (unsigned int i = 0; i < 5; ++i)
        items[i] = (struct Focal_DLItem){.op = FOCAL_DL_IMAGE,
            .arg = 4000 + i, .w = 18 * 8, .h = 18 * 8};
    ASSERT_TRUE(Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), 2) == 3);
    ASSERT_TRUE(icons.count == 2);
    ASSERT_TRUE(Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), 2) == 1);
    ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), 2));
    for (unsigned int i = 0; i < 5; ++i) ASSERT_TRUE(x70_vectors_find(&icons, 4000 + i, 18));
    /* An earlier retained row lies past the viewport. Spend the single
     * preparation slot on the icon entering the screen first. */
    x70_vectors_reset(&icons);
    layers[0].model.content.count = 2;
    items[0].y = 481 * 8;
    ASSERT_TRUE(Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), 1) == 1);
    ASSERT_TRUE(!x70_vectors_find(&icons, 4000, 18));
    ASSERT_TRUE(x70_vectors_find(&icons, 4001, 18));
    ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), 1));
    /* A screen larger than the atlas fails: its icons are all in use. */
    layers[0].model.content.count = 13;
    for (unsigned int i = 0; i < 13; ++i)
        items[i] = (struct Focal_DLItem){.op = FOCAL_DL_IMAGE,
            .arg = 3000 + i, .w = 120 * 8, .h = 120 * 8};
    ASSERT_TRUE(Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), X70_VECTORS_MAX) < 0);
    /* Rows past the viewport do not: the visible icons are placed and the
     * rest are not asked for again. */
    for (unsigned int i = 2; i < 13; ++i) items[i].y = 481 * 8;
    for (unsigned int frame = 0; frame < 2; ++frame)
        ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), 1 + frame * 12) ||
                    !frame);
    for (unsigned int i = 0; i < 2; ++i) ASSERT_TRUE(x70_vectors_find(&icons, 3000 + i, 120));
}

/* X-T20, WB shift grid with a LUT streaming: the colour plate's texture found
 * no room in the graphics pool, the frame failed with -113 and the whole
 * Focal session closed. The page draws without the plate instead. */
static unsigned int refused_id;
static int refusing_ensure(struct x70_vectors *v, const struct Focal_VectorAsset *assets,
                           unsigned int count, unsigned int height)
{
    for (unsigned int i = 0; i < count; ++i) if (assets[i].id == refused_id) return -1;
    return Focalized_x70EnsureVectors(v, assets, count, height);
}
static int never_colored(unsigned int id, unsigned int paint_set)
{ (void)id; (void)paint_set; return 0; }

UTEST(page_vectors, refused_artwork_leaves_the_rest_of_the_page)
{
    check_result = utest_result;
    Focal_LayerGL_init(&batch);
    struct Focal_PageVectors page = {0};
    struct x70_vectors icons;
    x70_vectors_init(&icons, 128, X70_VECTORS_RGBA8);
    struct Focal_Artwork refusing = {.ensure = refusing_ensure, .colored = never_colored,
                                     .budget_bytes = artwork.budget_bytes};
    struct Focal_DLItem items[2] = {
        {.op = FOCAL_DL_IMAGE, .arg = 1, .w = 473 * 8, .h = 408 * 8},
        {.op = FOCAL_DL_IMAGE, .arg = 10, .w = 473 * 8, .h = 408 * 8},
    };
    struct Focal_DLArena arena = {.items = items};
    struct Focal_Layer layers[1] = {{.model = {.id = 1, .parent = FOCAL_LAYER_NONE,
        .first_child = FOCAL_LAYER_NONE, .next_sibling = FOCAL_LAYER_NONE,
        .scale_x = 1, .scale_y = 1, .opacity = 1, .width = 720, .height = 480,
        .content = {.count = 2}},
        .draw = {.map_state = FOCAL_LAYER_MAP_STALE}}};
    struct Focal_LayerTree tree = {.layers = layers, .capacity = 1, .count = 1, .arena = &arena};
    refused_id = 1;
    ASSERT_TRUE(Focal_PageVectors_prepare(&page, &refusing, snapshot(&tree), &icons, 0) < 0);
    Focal_PageVectors_close(&page);
    refusing.keep_failed_missing = 1;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &refusing, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(!x70_vectors_find(&page.cache, 1, 408) && x70_vectors_find(&page.cache, 10, 408));
    /* Room again: the next frame adds it. */
    refused_id = 0;
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &refusing, snapshot(&tree), &icons, 0));
    ASSERT_TRUE(x70_vectors_find(&page.cache, 1, 408) && x70_vectors_find(&page.cache, 10, 408));
    Focal_PageVectors_close(&page);
}

UTEST(page_vectors, stock_bitmap_without_a_page_is_skipped)
{
    check_result = utest_result;
    Focal_LayerGL_init(&batch);
    struct Focal_PageVectors page = {0};
    struct x70_vectors icons;
    x70_vectors_init(&icons, 128, X70_VECTORS_RGBA8);
    struct Focal_DLItem items[2] = {
        {.op = FOCAL_DL_IMAGE, .arg = 100, .w = 18 * 8, .h = 18 * 8},
        /* GRID 24's stock bitmap. Its kind has no page; asking for one used
         * to end Focalized UI's runtime after a guide choice committed. */
        {.op = FOCAL_DL_IMAGE, .arg = 2661, .w = 30 * 8, .h = 30 * 8}};
    struct Focal_DLArena arena = {.items = items};
    struct Focal_Layer layers[1] = {{.model = {.id = 1, .parent = FOCAL_LAYER_NONE,
        .first_child = FOCAL_LAYER_NONE, .next_sibling = FOCAL_LAYER_NONE,
        .scale_x = 1, .scale_y = 1, .opacity = 1, .width = 720, .height = 480},
        .draw = {.map_state = FOCAL_LAYER_MAP_STALE}}};
    struct Focal_LayerTree tree = {.layers = layers, .capacity = 1, .count = 1, .arena = &arena};
    layers[0].model.content.count = 2;
    draws = 0;
    ASSERT_TRUE(!Focal_screenVectorsPrepare(&icons, &artwork, snapshot(&tree), X70_VECTORS_MAX));
    ASSERT_TRUE(x70_vectors_find(&icons, 100, 18) && !x70_vectors_find(&icons, 2661, 30));
    ASSERT_TRUE(!Focal_PageVectors_prepare(&page, &artwork, snapshot(&tree), &icons, 0));
    struct x70_vector_atlases atlases = {{&icons, &page.cache}};
    Focal_LayerGL_init(&batch);
    ASSERT_TRUE(!Focal_LayerGL_build(&batch, &tree, 720, 480, 0, &atlases));
    /* Only the icon with a page draws; the bitmap without one leaves no quad. */
    ASSERT_TRUE(batch.span_count == 1);
    Focal_PageVectors_close(&page);
}

/* A tree's images are listed again only when a layer's content draws
 * differently or a layer leaves, not when layers move or lay out the same
 * content again, nor when a draw's flights write a layer's position, bounds
 * origin, scale or opacity. */
UTEST(page_vectors, retained_images_follow_content)
{
    struct Focal_DLItem items[8] = {
        {.op = FOCAL_DL_IMAGE, .arg = 100, .w = 18 * 8, .h = 18 * 8},
        {.op = FOCAL_DL_IMAGE, .arg = 101, .w = 18 * 8, .h = 18 * 8},
        {.op = FOCAL_DL_IMAGE, .arg = 101, .w = 18 * 8, .h = 18 * 8},
        {.op = FOCAL_DL_IMAGE, .arg = 102, .w = 18 * 8, .h = 18 * 8}};
    struct Focal_DLArena arena = {.items = items, .item_capacity = 8, .items_used = 4};
    struct Focal_Layer layers[3];
    struct Focal_LayerTree tree, other;
    struct Focal_VectorList retained = {0};
    Focal_LayerTree_init(&tree, layers, 3, &arena, 0);
    const uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t row = Focal_Layer_add(&tree, root, 2, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, 720, 480);
    Focal_Layer_setFrame(&tree, row, 0, 0, 720, 40);
    Focal_Layer_setContent(&tree, root, (struct Focal_DLSpan){.first = 0, .count = 1});
    Focal_Layer_setContent(&tree, row, (struct Focal_DLSpan){.first = 1, .count = 1});
    ASSERT_EQ(Focal_collectRetainedVectors(&retained, &tree, 1.0f, 1.0f), 1);
    ASSERT_EQ(retained.count, 2u);
    ASSERT_EQ(retained.items[1].id, 101u);
    ASSERT_EQ(Focal_collectRetainedVectors(&retained, &tree, 1.0f, 1.0f), 0);
    Focal_LayerTree_drawn(&tree, 720, 480);
    Focal_Layer_setPosition(&tree, row, 0, 12);
    Focal_Layer_setOpacity(&tree, row, 0.5f);
    Focal_Layer_setBoundsOrigin(&tree, row, 0, 30);
    Focal_Layer_setScale(&tree, row, 0.9f, 0.9f, 0, 0);
    ASSERT_EQ(Focal_collectRetainedVectors(&retained, &tree, 1.0f, 1.0f), 0);
    /* The same content written again. */
    Focal_Layer_setContent(&tree, row, (struct Focal_DLSpan){.first = 2, .count = 1});
    ASSERT_EQ(Focal_collectRetainedVectors(&retained, &tree, 1.0f, 1.0f), 0);
    Focal_Layer_setContent(&tree, row, (struct Focal_DLSpan){.first = 3, .count = 1});
    ASSERT_EQ(Focal_collectRetainedVectors(&retained, &tree, 1.0f, 1.0f), 1);
    ASSERT_EQ(retained.count, 2u);
    ASSERT_EQ(retained.items[1].id, 102u);
    Focal_Layer_remove(&tree, row);
    ASSERT_EQ(Focal_collectRetainedVectors(&retained, &tree, 1.0f, 1.0f), 1);
    ASSERT_EQ(retained.count, 1u);
    /* Another tree is never taken for this one. */
    Focal_LayerTree_init(&other, layers, 3, &arena, 0);
    ASSERT_EQ(Focal_collectRetainedVectors(&retained, &other, 1.0f, 1.0f), 1);
    ASSERT_EQ(retained.count, 0u);
}

/* Listing again reports whether the list differs from the last listing. */
UTEST(page_vectors, visible_list_reports_changes)
{
    struct Focal_VectorList visible = {0};
    Focal_vectorListBegin(&visible);
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 100, 18, 0, 0));
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 101, 18, 0, 0));
    ASSERT_TRUE(Focal_vectorListChanged(&visible));
    Focal_vectorListBegin(&visible);
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 100, 18, 0, 0));
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 101, 18, 0, 0));
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 100, 18, 0, 0));
    ASSERT_FALSE(Focal_vectorListChanged(&visible));
    Focal_vectorListBegin(&visible);
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 100, 18, 0, 0));
    ASSERT_TRUE(Focal_vectorListChanged(&visible));
    Focal_vectorListBegin(&visible);
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 100, 18, 0, 0));
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 101, 20, 0, 0));
    ASSERT_TRUE(Focal_vectorListChanged(&visible));
    Focal_vectorListBegin(&visible);
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 100, 18, 0, 0));
    ASSERT_TRUE(!Focal_vectorListAdd(&visible, 101, 20, 0, 0));
    ASSERT_FALSE(Focal_vectorListChanged(&visible));
}

UTEST_MAIN()

/* An artwork that keeps going without a failed icon (the X-T20's) hides that the atlas is full: the visible icons
 * hold a place on every page the table's 64 entries use, so nothing can go for one more. It is repacked all the same. */
UTEST(page_vectors, a_full_icon_table_makes_room_when_failures_are_kept)
{
    static struct x70_vectors icons;
    static struct Focal_VectorDescriptors shown;
    struct Focal_Artwork keeps = artwork;
    keeps.keep_failed_missing = 1;
    memset(&shown, 0, sizeof shown);
    x70_vectors_init(&icons, X70_VECTORS_NATIVE_PAGE, X70_VECTORS_ALPHA8);
    for (unsigned int i = 0; i < X70_VECTORS_MAX; ++i) {
        const unsigned int id = 1000 + i;
        ASSERT_TRUE(!x70_vectors_ensure(&icons, &id, 1, 22));
    }
    ASSERT_EQ(icons.count, (unsigned int)X70_VECTORS_MAX);
    for (unsigned int i = 0; i < X70_VECTORS_MAX; i += 10)
        ASSERT_TRUE(!Focal_vectorListAdd(&shown.visible, 1000 + i, 22, 22, 0));
    ASSERT_TRUE(!Focal_vectorListAdd(&shown.visible, 2000, 22, 22, 0));
    ASSERT_EQ(Focal_screenVectorsPrepare(&icons, &keeps, &shown, 1), 0);
    for (unsigned int i = 0; i < shown.visible.count; ++i)
        ASSERT_TRUE(x70_vectors_find(&icons, shown.visible.items[i].id, 22) != 0);
    /* Settled: the next frame draws nothing new. */
    const unsigned int drawn = draws;
    ASSERT_EQ(Focal_screenVectorsPrepare(&icons, &keeps, &shown, 1), 0);
    ASSERT_EQ(draws, drawn);
}
