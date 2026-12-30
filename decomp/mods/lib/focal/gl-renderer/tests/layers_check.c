#include "layer_fixture.h"

UTEST(layer_gl, artwork_cell_row_order)
{
    struct scene scene;
    struct Focal_DLWriter writer;
    struct x70_vectors cache = {.count = 2, .rows_bottom_up = 1, .entries = {
        {.id = 1, .height = 8, .width = 8, .x = 2, .y = 4, .w = 8, .h = 8},
        {.id = 2, .height = 8, .width = 8, .x = 12, .y = 4, .w = 8, .h = 8},
    }};
    const struct x70_vector_atlases atlases = {.cache = {&cache}};
    scene_init(&scene);
    uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_IMAGE, 0, 0, 0, PX(8), PX(8), paint)->arg = 1;
    scene_item(&writer, FOCAL_DL_IMAGE, 0, PX(8), 0, PX(8), PX(8), paint)->arg = 2;
    scene_end(&writer, &scene, root);

    for (int deferred = 0; deferred < 2; ++deferred) {
        Focal_LayerGL_init(&batch);
        ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 32, 32, 0,
                                        deferred ? NULL : &atlases));
        if (deferred) ASSERT_EQ(0, Focal_LayerGL_resolveImages(&batch, &atlases));
        EXPECT_EQ(12, batch.vertices[0].v);
        EXPECT_EQ(4, batch.vertices[2].v);
        EXPECT_EQ(12, batch.vertices[4].v);
        EXPECT_EQ(4, batch.vertices[6].v);
    }
}

UTEST(layer_gl, composition)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_LayerMap map;
    uint16_t root, seven, nine;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    seven = add(&scene, root, 7, 0);
    nine = add(&scene, seven, 9, 0);
    Focal_Layer_setPosition(&scene.tree, seven, 10.0f, 0.0f);
    Focal_Layer_setOpacity(&scene.tree, seven, 0.5f);
    Focal_Layer_setPosition(&scene.tree, nine, 0.0f, 3.0f);
    Focal_Layer_setScale(&scene.tree, nine, 2.0f, 2.0f, 5.0f, 5.0f);
    Focal_Layer_setOpacity(&scene.tree, nine, 0.5f);

    Focal_Layer_contentMap(&scene.tree, nine, &map);
    expect(near(map.scale_x, 2.0f) && near(map.scale_y, 2.0f) &&
           near(map.x, 5.0f) && near(map.y, -2.0f) &&
           near(map.opacity, 0.25f), "child map scales about its anchor inside its parent");
    Focal_Layer_setScale(&scene.tree, nine, 2.0f, 3.0f, 5.0f, 5.0f);
    Focal_Layer_contentMap(&scene.tree, nine, &map);
    expect(near(map.scale_x, 2.0f) && near(map.scale_y, 3.0f) &&
           near(map.x, 5.0f) && near(map.y, -7.0f),
           "axis scales compose independently around their anchors");
}

UTEST(layer_gl, unscaled_rounding)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    uint16_t root, seven;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    seven = add(&scene, root, 7, 0);
    Focal_Layer_setPosition(&scene.tree, seven, 0.3f, 0.0f);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 4, 0, PX(10), PX(10), paint);
    scene_end(&writer, &scene, seven);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "translated build succeeds");
    expect(batch.vertices[0].x == 1 && batch.vertices[1].x == 11,
           "translated corners round at their composited position");
}

/* A 1024x768 viewfinder's own pixels, laid out 720 wide: stock's battery at
 * (811,734) 34x15 and its plate from x 1022 to 1026 draw where stock places
 * them, and the artwork is asked for at the size it has there. */
UTEST(layer_gl, native_viewport_artwork_and_boxes_land_on_output_pixels)
{
    static struct scene scene;
    struct Focal_DLWriter writer;
    const float layout = 720.0f / 1024.0f;
    check_result = utest_result;
    scene_init(&scene);
    add(&scene, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&scene.tree, 0, 0, 0, 720, 540);
    scene_begin(&writer, &scene);
#define NATIVE(value) ((int)((value) * layout * FOCAL_DL_SUBPIXEL))
    fill(&writer, 0, NATIVE(1020), 0, NATIVE(4), NATIVE(768), paint);
    struct Focal_DLItem *battery = scene_item(&writer, FOCAL_DL_IMAGE, 0, NATIVE(811), NATIVE(734),
                                             NATIVE(34), NATIVE(15), paint);
    battery->arg = 0xff000076u;
    /* Too large for its page natively: asked for at the layout's size, stretched. */
    struct Focal_DLItem *wide = scene_item(&writer, FOCAL_DL_IMAGE, 0, 0, 0, PX(200), PX(40), paint);
    wide->arg = 0xff000099u;
#undef NATIVE
    scene_end(&writer, &scene, 0);
    batch.viewport_scale = 1;
    batch.viewport_width = 1024;
    batch.viewport_height = 768;
    const int result = Focal_LayerGL_build(&batch, &scene.tree, 720, 540, 0, 0);
    batch.viewport_scale = 0;
    batch.viewport_width = batch.viewport_height = 0;
    ASSERT_EQ(result, 0);
    ASSERT_EQ(batch.vertices[0].x, 1020);
    ASSERT_EQ(batch.vertices[2].x, 1024);
    ASSERT_EQ(batch.vertices[2].y, 768);
    ASSERT_EQ(batch.image_count, 2u);
    ASSERT_EQ(batch.images[0].width, 34u);
    ASSERT_EQ(batch.images[0].height, 15u);
    ASSERT_EQ(batch.images[0].box[0], 811);
    ASSERT_EQ(batch.images[0].box[1], 734);
    ASSERT_EQ(batch.images[0].box[2], 845);
    ASSERT_EQ(batch.images[0].box[3], 749);
    ASSERT_EQ(batch.images[1].width, 200u);
    ASSERT_EQ(batch.images[1].height, 57u);
    ASSERT_EQ(batch.images[1].box[2], 284);
}

/* Focal_reflectLayer in a native viewport: the forward chevron is the back one mirrored. Its quad is drawn,
 * from the right edge to the left one, over the pixels the unmirrored picture would take. */
UTEST(layer_gl, native_viewport_draws_a_mirrored_picture)
{
    static struct scene scene;
    struct Focal_DLWriter writer;
    check_result = utest_result;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t seven = add(&scene, root, 7, 0);
    Focal_Layer_setFrame(&scene.tree, root, 0, 0, 720, 480);
    Focal_Layer_setFrame(&scene.tree, seven, 100, 40, 24, 24);
    Focal_Layer_setScale(&scene.tree, seven, -1.0f, 1.0f, 12, 12);
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_IMAGE, 0, 0, 0, PX(24), PX(24), paint)->arg = 0xff000076u;
    scene_end(&writer, &scene, seven);
    batch.viewport_scale = 1;
    batch.viewport_width = 900;
    batch.viewport_height = 600;
    const int result = Focal_LayerGL_build(&batch, &scene.tree, 720, 480, 0, 0);
    batch.viewport_scale = 0;
    batch.viewport_width = batch.viewport_height = 0;
    ASSERT_EQ(result, 0);
    ASSERT_EQ(batch.image_count, 1u);
    ASSERT_EQ(batch.images[0].width, 30u);
    ASSERT_EQ(batch.images[0].box[0], 155);
    ASSERT_EQ(batch.images[0].box[2], 125);
    ASSERT_EQ(batch.images[0].box[1], 50);
    ASSERT_EQ(batch.images[0].box[3], 80);
}

UTEST(layer_gl, clip_moves_with_layer)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    uint16_t root, seven;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    seven = add(&scene, root, 7, FOCAL_LAYER_INLINE);
    Focal_Layer_setPosition(&scene.tree, seven, 20.0f, 0.0f);
    /* The root clips to 50 px and draws layer 7 inline between its clip items. */
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_CLIP_PUSH, 0, 0, 0, PX(50), PX(50), 0);
    scene_item(&writer, FOCAL_DL_SUBLAYER, 0, 0, 0, 0, 0, 0)->arg = seven;
    scene_item(&writer, FOCAL_DL_CLIP_POP, 0, 0, 0, 0, 0, 0);
    scene_end(&writer, &scene, root);
    /* Layer 7's own clip is in its content, so it moves with the layer. */
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_CLIP_PUSH, 0, 0, 0, PX(40), PX(40), 0);
    fill(&writer, 0, 0, 0, PX(10), PX(10), paint);
    scene_item(&writer, FOCAL_DL_CLIP_POP, 0, 0, 0, 0, 0, 0);
    scene_end(&writer, &scene, seven);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "clipped build succeeds");
    expect(batch.span_count == 1 && batch.spans[0].clip[0] == 20 &&
           batch.spans[0].clip[2] == 50, "layer clip moves and intersects the root clip");
}

UTEST(layer_gl, scaled_layer)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    uint16_t root, seven, nine;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    seven = add(&scene, root, 7, 0);
    nine = add(&scene, seven, 9, 0);
    Focal_Layer_setOpacity(&scene.tree, seven, 0.5f);
    Focal_Layer_setScale(&scene.tree, nine, 2.0f, 2.0f, 5.0f, 5.0f);
    Focal_Layer_setPosition(&scene.tree, nine, 0.0f, 3.0f);
    Focal_Layer_setOpacity(&scene.tree, nine, 0.5f);
    scene_begin(&writer, &scene);
    fill(&writer, 0, PX(5), PX(5), PX(2), PX(2), paint);
    scene_end(&writer, &scene, nine);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "scaled build succeeds");
    expect(batch.vertices[0].x == 5 && batch.vertices[0].y == 8 &&
           batch.vertices[2].x == 9 && batch.vertices[2].y == 12,
           "scaled corners map about the anchor");
    expect(batch.vertices[0].rgba[3] == 50, "opacity multiplies down the tree");
}

UTEST(layer_gl, custom_transforms_and_clips)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    uint16_t root, child;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    child = add(&scene, root, 7, 0);
    Focal_Layer_setPosition(&scene.tree, child, 10.0f, 3.0f);
    Focal_Layer_setScale(&scene.tree, child, 2.0f, 2.0f, 0.0f, 0.0f);
    Focal_Layer_setOpacity(&scene.tree, child, 0.5f);
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_CLIP_PUSH, 0, 0, 0, PX(20), PX(20), 0);
    const struct Focal_LayerGLCustomValues values = {0x12345678u, 0x563412u};
    item = Focal_DL_writeCustom(&writer, 3, &values, sizeof values);
    item->x = PX(2); item->y = PX(4); item->w = PX(6); item->h = PX(8);
    scene_item(&writer, FOCAL_DL_CLIP_POP, 0, 0, 0, 0, 0, 0);
    scene_end(&writer, &scene, child);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "custom build succeeds");
    expect(batch.custom_count == 1 && batch.span_count == 1 &&
           batch.spans[0].texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE, "custom emits an ordered barrier");
    const struct Focal_LayerGLCustomFrame snapshot = batch.custom[0].frame;
    const struct Focal_LayerGLCustomFrame *f = &snapshot;
    memset(scene.arena.text, 0, scene.arena.text_used);
    const struct Focal_LayerGLCustomValues received = Focal_LayerGL_readValues(f);
    expect(f->box[0] == 14 && f->box[1] == 11 && f->box[2] == 26 && f->box[3] == 27,
           "custom box moves and scales with its layer");
    expect(f->scissor[0] == 10 && f->scissor[1] == 3 && f->scissor[2] == 50 && f->scissor[3] == 43,
           "custom clip moves and scales");
    expect(near(f->opacity, 0.5f) && received.value == 0x12345678u && received.param == 0x563412u &&
           batch.custom[0].id == 3, "custom receives composed opacity and payload");
    Focal_LayerGL_releaseStorage(&batch);
    Focal_Layer_remove(&scene.tree, 0);
}

UTEST(layer_gl, bad_table)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    uint16_t root;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_SUBLAYER, 0, 0, 0, 0, 0, 0)->arg = 99;
    scene_end(&writer, &scene, root);
    Focal_LayerGL_init(&batch);
    expect(build(&scene, 100, 100) == -1, "a sublayer item naming no layer fails the build");
}

UTEST(layer_gl, scrolled_content)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_LayerMap map;
    uint16_t root, seven, nine;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    seven = add(&scene, root, 7, 0);
    nine = add(&scene, seven, 9, 0);
    Focal_Layer_setBoundsOrigin(&scene.tree, seven, 0.0f, 4.0f);
    Focal_Layer_setScale(&scene.tree, nine, 2.0f, 2.0f, 5.0f, 5.0f);
    Focal_Layer_setPosition(&scene.tree, nine, 0.0f, 3.0f);
    Focal_Layer_contentMap(&scene.tree, seven, &map);
    expect(near(map.y, -4.0f), "a layer's content map includes its scroll");
    Focal_Layer_frameMap(&scene.tree, seven, &map);
    expect(near(map.y, 0.0f), "a layer's frame map excludes its own scroll");
    Focal_Layer_frameMap(&scene.tree, nine, &map);
    expect(near(map.y, -6.0f), "a sublayer's box scrolls with its parent's content");

    /* The layer's frame paints its box; its content scrolls. */
    scene_begin(&writer, &scene);
    fill(&writer, 1, 0, PX(10), PX(10), PX(10), paint);
    fill(&writer, 0, 0, PX(10), PX(10), PX(10), RGBA(0, 0, 0, 255));
    scene_end(&writer, &scene, seven);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "scrolled build succeeds");
    expect(batch.vertices[0].y == 10 && batch.vertices[4].y == 6,
           "the layer frame paints its box; its content scrolls");
}

UTEST(layer_gl, closed_popup)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    uint16_t root, closed, open;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    closed = add(&scene, root, 21, 0);
    open = add(&scene, root, 22, 0);
    Focal_Layer_setOpacity(&scene.tree, closed, 0.0f);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(100), PX(100), paint);
    fill(&writer, 0, 0, 0, PX(40), PX(40), paint);
    scene_end(&writer, &scene, closed);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(100), PX(100), RGBA(0, 0, 0, 0));
    scene_end(&writer, &scene, open);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "closed-popup build succeeds");
    expect(batch.quads == 0, "hidden popup layers and a transparent paint add no quads");
    expect(batch.span_count == 0, "hidden popup layers start no span");
}

UTEST(layer_gl, opaque_cover)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    uint16_t root, layer;
    scene_init(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    layer = add(&scene, root, 31, FOCAL_LAYER_OPAQUE);
    Focal_Layer_setPosition(&scene.tree, layer, 0.0f, 4.0f);
    Focal_Layer_setBoundsOrigin(&scene.tree, layer, 0.0f, 20.0f);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(100), PX(100), paint);
    scene_end(&writer, &scene, root);
    scene_begin(&writer, &scene);
    fill(&writer, 1, PX(10), PX(10), PX(50), PX(40), paint);
    fill(&writer, 0, PX(10), PX(30), PX(50), PX(10), paint);
    scene_end(&writer, &scene, layer);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "opaque-layer build succeeds");
    expect(batch.cover_count == 1 && batch.covers[0].quad == 1 &&
           batch.covers[0].bounds[0] == 10 && batch.covers[0].bounds[1] == 14 &&
           batch.covers[0].bounds[2] == 60 && batch.covers[0].bounds[3] == 54,
           "an opaque layer covers its frame from its first quad");
    Focal_Layer_setOpacity(&scene.tree, layer, 0.5f);
    expect(!build(&scene, 100, 100) && batch.cover_count == 0,
           "a translucent opaque layer covers nothing");
}

UTEST(layer_gl, stale_inline_reference)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    uint16_t child = add(&scene, root, 2, FOCAL_LAYER_INLINE);
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_SUBLAYER, 0, 0, 0, 0, 0, 0)->arg = child;
    scene_end(&writer, &scene, root);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(10), PX(10), paint);
    scene_end(&writer, &scene, child);
    Focal_LayerGL_init(&batch);
    Focal_Layer_remove(&scene.tree, child);
    expect(!build(&scene, 100, 100) && batch.quads == 0,
           "a removed inline child is absent before the parent's next layout");

    uint16_t reused = add(&scene, root, 3, 0);
    expect(reused == child, "the removed slot is reused");
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(10), PX(10), paint);
    scene_end(&writer, &scene, reused);
    expect(!build(&scene, 100, 100) && batch.quads == 1,
           "a reused hosted slot is drawn once through its child list");

    uint16_t parent = add(&scene, root, 4, 0);
    Focal_Layer_move(&scene.tree, reused, parent, FOCAL_LAYER_NONE);
    Focal_Layer_setFlags(&scene.tree, reused, FOCAL_LAYER_INLINE);
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_SUBLAYER, 0, 0, 0, 0, 0, 0)->arg = reused;
    scene_end(&writer, &scene, parent);
    expect(!build(&scene, 100, 100) && batch.quads == 1,
           "a reparented inline child is drawn only through its new parent");
}

/* More clipped rows than the span budget must leave room for visible work. */
UTEST(layer_gl, clipped_span_budget)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    static struct Focal_DLItem items[(FOCAL_LAYER_GL_SPANS + 1) * 3 + 1];
    scene_init(&scene);
    Focal_DLArena_init(&scene.arena, items, sizeof items / sizeof items[0],
                      scene.text, SCENE_TEXT);
    uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    for (unsigned int i = 0; i <= FOCAL_LAYER_GL_SPANS; ++i) {
        scene_item(&writer, FOCAL_DL_CLIP_PUSH, 0, 0, 0, PX(10), PX(10), 0);
        fill(&writer, 0, PX(20), PX(20), PX(10), PX(10), paint);
        scene_item(&writer, FOCAL_DL_CLIP_POP, 0, 0, 0, 0, 0, 0);
    }
    fill(&writer, 0, 0, 0, PX(10), PX(10), paint);
    scene_end(&writer, &scene, root);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "clipped rows do not exhaust spans");
    expect(batch.quads == 1 && batch.span_count == 1,
           "only the visible rectangle consumes a quad and span");
}

UTEST(layer_gl, resident_glyph_at_another_size)
{
    static struct x70_glyphs atlas;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    struct Focal_DLItem *text = Focal_DL_writeText(&writer, "AB", 2);
    ASSERT_TRUE(text != 0);
    text->b = 20;
    text->rgba = paint;
    scene_end(&writer, &scene, root);
    atlas.glyphs[0] = (struct x70_glyph){.code = 'A', .size = 10, .page = 2,
                                         .left = 1, .top = 2, .w = 4, .h = 6};
    atlas.count = 1;
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(1u, batch.quads);
    EXPECT_EQ(2, batch.vertices[0].x);
    EXPECT_EQ(4, batch.vertices[0].y);
    EXPECT_EQ(10, batch.vertices[1].x);
    EXPECT_EQ(2u, batch.blank_glyphs);
    EXPECT_EQ(1u, batch.blank_layer_count);
    EXPECT_EQ(4u, batch.glyph_pages);
}

UTEST(layer_gl, condensed_substitutes_use_the_resident_advance)
{
    static struct x70_glyphs atlas;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    struct Focal_DLItem *text = Focal_DL_writeText(&writer, "AA", 2);
    ASSERT_TRUE(text != 0);
    text->a = X70_FONT_CONDENSED(X70_FONT_FIT, 8);
    text->b = 20;
    text->rgba = paint;
    scene_end(&writer, &scene, root);
    atlas.tracking = -2;
    atlas.glyphs[0] = (struct x70_glyph){.code = 'A', .size = 20, .advance = 18 * X70_GLYPH_SUBPIXEL,
                                         .w = 12, .h = 18};
    atlas.count = 1;
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    ASSERT_EQ(batch.quads, 2u);
    EXPECT_EQ(2u, batch.blank_glyphs);
    EXPECT_EQ(batch.vertices[1].x, 9);
    EXPECT_EQ(batch.vertices[4].x, 12);
}

/* Layout condensed a text with substitute advances; its real glyphs, resident
 * now, are wider than the cell, so the draw takes the next level that fits. */
UTEST(layer_gl, condensed_text_refits_its_real_glyphs)
{
    static struct x70_glyphs atlas;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_CLIP_PUSH, 0, 0, 0, PX(20), PX(20), 0);
    struct Focal_DLItem *text = Focal_DL_writeText(&writer, "AA", 2);
    ASSERT_TRUE(text != 0);
    text->a = X70_FONT_CONDENSED(X70_FONT_FIT, 4);
    text->b = 20;
    text->rgba = paint;
    scene_item(&writer, FOCAL_DL_CLIP_POP, 0, 0, 0, 0, 0, 0);
    scene_end(&writer, &scene, root);
    atlas.glyphs[0] = (struct x70_glyph){.code = 'A', .size = X70_GLYPH_SIZE(20, 17),
                                         .advance = 12 * X70_GLYPH_SUBPIXEL, .w = 10, .h = 18};
    atlas.glyphs[1] = (struct x70_glyph){.code = 'A', .size = X70_GLYPH_SIZE(20, 16),
                                         .advance = 9 * X70_GLYPH_SUBPIXEL, .w = 8, .h = 18};
    atlas.count = 2;
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    ASSERT_EQ(2u, batch.quads);
    EXPECT_EQ(9, batch.vertices[4].x);
    EXPECT_EQ(0u, batch.blank_glyphs);
    EXPECT_EQ(0u, batch.unfit_texts);
}

UTEST(layer_gl, fractional_text_keeps_pixel_rounding)
{
    static struct x70_glyphs atlas;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    struct Focal_DLItem *text = Focal_DL_writeText(&writer, "AAA", 3);
    ASSERT_TRUE(text != 0);
    text->x = PX(4) + PX(1) / 2;
    text->y = PX(3);
    text->b = 10;
    text->c = (uint8_t)-2;
    text->rgba = 0xff332211u;
    scene_end(&writer, &scene, root);
    atlas.glyphs[0] = (struct x70_glyph){.code = 'A', .size = 10, .w = 2, .h = 3,
                                         .advance = 5 * X70_GLYPH_SUBPIXEL / 4};
    atlas.count = 1;
    Focal_Layer_setScale(&scene.tree, root, 1.5f, 1.5f, 0.0f, 0.0f);
    Focal_Layer_setOpacity(&scene.tree, root, 0.5f);
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    ASSERT_EQ(3u, batch.quads);
    EXPECT_EQ(8, batch.vertices[0].x);
    EXPECT_EQ(8, batch.vertices[4].x);
    EXPECT_EQ(8, batch.vertices[8].x);
    EXPECT_EQ(5, batch.vertices[0].y);
    EXPECT_EQ(128, batch.vertices[0].rgba[3]);
}

UTEST(layer_gl, only_potentially_visible_missing_glyphs_count)
{
    static const struct x70_glyphs empty_atlas;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    uint16_t row = add(&scene, root, 2, 0);
    scene_begin(&writer, &scene);
    struct Focal_DLItem *text = Focal_DL_writeText(&writer, "A", 1);
    ASSERT_TRUE(text != 0);
    text->x = PX(20);
    text->b = 20;
    text->rgba = paint;
    scene_end(&writer, &scene, row);
    Focal_LayerGL_init(&batch);

    Focal_Layer_setPosition(&scene.tree, row, 0.0f, 900.0f);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 720, 480, &empty_atlas, 0));
    EXPECT_EQ(0u, batch.blank_glyphs);
    EXPECT_EQ(0u, batch.blank_layer_count);

    /* A glyph may overhang its baseline above the display's lower edge. */
    Focal_Layer_setPosition(&scene.tree, row, 0.0f, 490.0f);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 720, 480, &empty_atlas, 0));
    EXPECT_EQ(1u, batch.blank_glyphs);

    Focal_Layer_setScale(&scene.tree, row, 1.0f, -0.5f, 0.0f, 0.0f);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 720, 480, &empty_atlas, 0));
    EXPECT_EQ(1u, batch.blank_glyphs);

    Focal_Layer_setPosition(&scene.tree, row, 0.0f, 900.0f);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 720, 480, &empty_atlas, 0));
    EXPECT_EQ(0u, batch.blank_glyphs);

    Focal_Layer_setScale(&scene.tree, row, 1.0f, 1.0f, 0.0f, 0.0f);
    Focal_Layer_setPosition(&scene.tree, row, -402.0f, 100.0f);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 720, 480, &empty_atlas, 0));
    EXPECT_EQ(0u, batch.blank_glyphs);

    text->a = FOCAL_LAYER_GL_FONT_HEAVY;
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 720, 480, &empty_atlas, 0));
    EXPECT_EQ(1u, batch.blank_glyphs);
}

/* A text laid out as `label` at 20 pixels on layer `index`. */
static struct Focal_DLItem *glyph_text(struct scene *scene, uint16_t index, const char *label)
{
    struct Focal_DLWriter writer;
    scene_begin(&writer, scene);
    struct Focal_DLItem *text = Focal_DL_writeText(&writer, label, (uint32_t)strlen(label));
    assert(text);
    text->b = 20;
    text->rgba = paint;
    scene_end(&writer, scene, index);
    return text;
}

static struct x70_glyph glyph_cell(unsigned int code)
{
    return (struct x70_glyph){.code = code, .size = 20, .advance = 10 * X70_GLYPH_SUBPIXEL,
                              .w = 6, .h = 8};
}

UTEST(layer_gl, unchanged_text_resolves_its_glyphs_once)
{
    static struct x70_glyphs atlas;
    struct scene scene;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    struct Focal_DLItem *text = glyph_text(&scene, root, "AB");
    atlas.glyphs[0] = glyph_cell('A');
    atlas.glyphs[1] = glyph_cell('B');
    atlas.count = 2;
    atlas.generation = 1;
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(2u, batch.quads);
    EXPECT_EQ(2u, batch.glyph_lookups);
    const int second_x = batch.vertices[4].x;

    /* Later frames, the layer moved: the glyphs come from the text's run. */
    Focal_Layer_setPosition(&scene.tree, root, 3.0f, 0.0f);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(2u, batch.quads);
    EXPECT_EQ(0u, batch.glyph_lookups);
    EXPECT_EQ(second_x + 3, batch.vertices[4].x);

    /* Laid out again unchanged: the new list keeps the run. */
    Focal_LayerTree_drawn(&scene.tree, 100, 100);
    text = glyph_text(&scene, root, "AB");
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(2u, batch.quads);
    EXPECT_EQ(0u, batch.glyph_lookups);

    /* Another size is another run. */
    text->b = 24;
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(2u, batch.glyph_lookups);
    text->b = 20;
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(2u, batch.glyph_lookups);
    EXPECT_EQ(2u, batch.quads);
}

UTEST(layer_gl, changed_text_resolves_its_glyphs)
{
    static struct x70_glyphs atlas;
    struct scene scene;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    glyph_text(&scene, root, "AB");
    atlas.glyphs[0] = glyph_cell('A');
    atlas.glyphs[1] = glyph_cell('B');
    atlas.glyphs[2] = glyph_cell('C');
    atlas.count = 3;
    atlas.generation = 1;
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(2u, batch.glyph_lookups);

    glyph_text(&scene, root, "CAB");
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(3u, batch.quads);
    EXPECT_EQ(3u, batch.glyph_lookups);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(0u, batch.glyph_lookups);
}

UTEST(layer_gl, a_late_glyph_updates_its_text)
{
    static struct x70_glyphs atlas;
    struct scene scene;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    glyph_text(&scene, root, "AB");
    atlas.glyphs[0] = glyph_cell('B');
    atlas.count = 1;
    atlas.generation = 1;
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(1u, batch.quads);
    EXPECT_EQ(1u, batch.blank_glyphs);
    EXPECT_EQ(2u, batch.glyph_lookups);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(1u, batch.blank_glyphs);
    EXPECT_EQ(0u, batch.glyph_lookups);

    /* 'A' arrives before 'B' in the atlas's order: B's index moves. */
    atlas.glyphs[1] = atlas.glyphs[0];
    atlas.glyphs[0] = glyph_cell('A');
    atlas.glyphs[0].page = 1;
    atlas.count = 2;
    ++atlas.generation;
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 100, 100, &atlas, 0));
    EXPECT_EQ(2u, batch.quads);
    EXPECT_EQ(0u, batch.blank_glyphs);
    EXPECT_EQ(2u, batch.glyph_lookups);
    EXPECT_EQ(3u, batch.glyph_pages);
}

/* ---- Dim ---------------------------------------------------------------- */

#define DIM_QUADS 256
static struct Focal_LayerGLVertex scrim_vertices[DIM_QUADS * 4];
static struct x70_glyphs dim_atlas;

/* An opaque page of rectangles, a gradient, a border, a shadow and text. */
static uint16_t dim_page(struct scene *scene, uint16_t root)
{
    struct Focal_DLWriter writer;
    const uint16_t page = add(scene, root, 7, FOCAL_LAYER_OPAQUE);
    Focal_Layer_setFrame(&scene->tree, page, 0, 0, 200, 120);
    scene_begin(&writer, scene);
    fill(&writer, 1, 0, 0, PX(200), PX(120), RGBA(31, 97, 203, 255));
    fill(&writer, 0, PX(10), PX(10), PX(40), PX(20), RGBA(255, 255, 255, 200));
    scene_item(&writer, FOCAL_DL_RECT, 0, PX(60), PX(10), PX(40), PX(30),
               RGBA(250, 128, 3, 255))->arg = 0x08080808u;
    struct Focal_DLItem *gradient = scene_item(&writer, FOCAL_DL_GRADIENT, 0,
        PX(110), PX(10), PX(40), PX(30), RGBA(255, 10, 77, 255));
    gradient->arg = RGBA(2, 201, 133, 90);
    struct Focal_DLItem *border = scene_item(&writer, FOCAL_DL_BORDER, 0,
        PX(10), PX(50), PX(60), PX(40), RGBA(119, 221, 51, 255));
    border->arg = 0x02020202u;
    border->a = 6;
    border->b = 0xf;
    struct Focal_DLItem *shadow = scene_item(&writer, FOCAL_DL_SHADOW, 0,
        PX(100), PX(60), PX(60), PX(30), RGBA(9, 17, 33, 160));
    shadow->a = 6;
    shadow->arg = 2;
    struct Focal_DLItem *text = Focal_DL_writeText(&writer, "AAA", 3);
    assert(text);
    text->x = PX(20);
    text->y = PX(100);
    text->b = 10;
    text->rgba = RGBA(201, 99, 255, 255);
    scene_end(&writer, scene, page);
    dim_atlas.glyphs[0] = (struct x70_glyph){.code = 'A', .size = 10, .w = 6, .h = 8,
                                             .advance = 7 * X70_GLYPH_SUBPIXEL};
    dim_atlas.count = 1;
    return page;
}

static int same_place(const struct Focal_LayerGLVertex *a, const struct Focal_LayerGLVertex *b)
{
    return a->x == b->x && a->y == b->y && a->u == b->u && a->v == b->v;
}

/* Dimming a page gives the colors a black layer at opacity s over it gives,
 * without that layer's quad. */
UTEST(layer_gl, dim_darkens_colors_as_a_black_layer_does)
{
    check_result = utest_result;
    static const float levels[] = {0.0f, 0.25f, 0.4f, 1.0f};
    for (unsigned int level = 0; level < sizeof levels / sizeof levels[0]; ++level) {
        const float s = levels[level];
        struct scene scene;
        struct Focal_DLWriter writer;

        /* The page under a full-screen black layer at opacity s. */
        scene_init(&scene);
        uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
        Focal_Layer_setFrame(&scene.tree, root, 0, 0, 200, 120);
        (void)dim_page(&scene, root);
        const uint16_t black = add(&scene, root, 9, 0);
        Focal_Layer_setFrame(&scene.tree, black, 0, 0, 200, 120);
        scene_begin(&writer, &scene);
        fill(&writer, 1, 0, 0, PX(200), PX(120), RGBA(0, 0, 0, 255));
        scene_end(&writer, &scene, black);
        Focal_Layer_setOpacity(&scene.tree, black, s);
        Focal_LayerGL_init(&batch);
        ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 200, 120, &dim_atlas, 0));
        const unsigned int scrim_quads = batch.quads;
        const unsigned int black_quads = s > 0.0f ? 1u : 0u;
        ASSERT_TRUE(scrim_quads > 20u + black_quads && scrim_quads <= DIM_QUADS);
        memcpy(scrim_vertices, batch.vertices, scrim_quads * 4u * sizeof scrim_vertices[0]);
        if (black_quads) {
            const struct Focal_LayerGLVertex *last = &scrim_vertices[(scrim_quads - 1u) * 4u];
            expect(last[0].x == 0 && last[0].y == 0 && last[2].x == 200 && last[2].y == 120 &&
                   last[0].rgba[0] == 0 && last[0].rgba[1] == 0 && last[0].rgba[2] == 0 &&
                   last[0].rgba[3] == (unsigned char)(s * 255.0f + 0.5f),
                   "the black layer's quad is the last one");
        }
        const unsigned int scrim_covers = batch.cover_count;

        /* The same page with no black layer, dimmed by s. */
        scene_init(&scene);
        root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
        Focal_Layer_setFrame(&scene.tree, root, 0, 0, 200, 120);
        const uint16_t page = dim_page(&scene, root);
        Focal_Layer_setDim(&scene.tree, page, s);
        Focal_LayerGL_init(&batch);
        ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 200, 120, &dim_atlas, 0));
        ASSERT_EQ(scrim_quads - black_quads, batch.quads);
        /* The opaque page still covers what is under it. */
        EXPECT_EQ(1u, batch.cover_count);
        EXPECT_EQ(scrim_covers, batch.cover_count);

        const unsigned int level_dim = (unsigned int)(s * 255.0f + 0.5f);
        int places = 1, alphas = 1, colors = 1, darkened = 0;
        for (unsigned int i = 0; i < batch.quads * 4u; ++i) {
            const struct Focal_LayerGLVertex *dim = &batch.vertices[i];
            const struct Focal_LayerGLVertex *plain = &scrim_vertices[i];
            places &= same_place(dim, plain);
            alphas &= dim->rgba[3] == plain->rgba[3];
            for (unsigned int channel = 0; channel < 3; ++channel) {
                const unsigned char wanted =
                    (unsigned char)((plain->rgba[channel] * (255u - level_dim) + 127u) / 255u);
                colors &= dim->rgba[channel] == wanted;
                darkened |= dim->rgba[channel] != plain->rgba[channel];
            }
        }
        expect(places, "a dimmed quad keeps its corners and texels");
        expect(alphas, "a dimmed quad keeps its alpha");
        expect(colors, "each channel is what black at that alpha over it leaves");
        expect(darkened == (s > 0.0f), "only a dim changes a color");
    }
}

UTEST(layer_gl, nested_dims_multiply)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t outer = add(&scene, root, 7, 0);
    const uint16_t inner = add(&scene, outer, 9, 0);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(40), PX(40), RGBA(200, 100, 50, 255));
    scene_end(&writer, &scene, outer);
    scene_begin(&writer, &scene);
    fill(&writer, 0, PX(50), 0, PX(40), PX(40), RGBA(200, 100, 50, 128));
    scene_end(&writer, &scene, inner);
    Focal_Layer_setDim(&scene.tree, outer, 0.5f);
    Focal_Layer_setDim(&scene.tree, inner, 0.5f);
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    ASSERT_EQ(2u, batch.quads);
    const unsigned char *first = batch.vertices[0].rgba, *second = batch.vertices[4].rgba;
    expect(first[0] == 100 && first[1] == 50 && first[2] == 25 && first[3] == 255,
           "a layer's own dim darkens its colors");
    expect(second[0] == 49 && second[1] == 25 && second[2] == 12 && second[3] == 128,
           "a descendant is dimmed by its ancestors too");
    /* Back at 0 the colors are the items'. */
    Focal_Layer_setDim(&scene.tree, outer, 0.0f);
    Focal_Layer_setDim(&scene.tree, inner, 0.0f);
    ASSERT_EQ(0, build(&scene, 100, 100));
    expect(batch.vertices[0].rgba[0] == 200 && batch.vertices[4].rgba[2] == 50,
           "no dim leaves the colors alone");
    Focal_LayerGL_releaseStorage(&batch);
}

static int dim_draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    (void)frame;
    return 0;
}

static int can_dim(const struct scene *scene, uint16_t index)
{
    return Focal_Layer_canDim(&scene->tree, index, Focal_LayerGL_undimmedDrawers);
}

/* Every custom frame carries the light its dim leaves, and the batch adds
 * nothing over an item. A page can carry the dim only while each drawer it
 * holds takes that light out of its own colors and nothing in it is
 * filtered. */
UTEST(layer_gl, a_page_can_dim_when_everything_in_it_does)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    const int plain = Focal_LayerGL_registerCustom(&(struct Focal_LayerGLCustom){.draw = dim_draw});
    const int dims = Focal_LayerGL_registerCustom(
        &(struct Focal_LayerGLCustom){.draw = dim_draw, .dims = 1});
    ASSERT_TRUE(plain > 0 && dims > 0);
    Focal_LayerGL_customEnable(dims, 1);
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t page = add(&scene, root, 7, FOCAL_LAYER_OPAQUE);
    const uint16_t group = add(&scene, page, 8, 0);
    const uint16_t drawn = add(&scene, group, 9, 0);
    const uint16_t last = add(&scene, page, 10, 0);
    const uint16_t beside = add(&scene, root, 11, FOCAL_LAYER_OPAQUE);
    const struct Focal_LayerGLCustomValues values = {1u, 2u};
    scene_begin(&writer, &scene);
    item = Focal_DL_writeCustom(&writer, (uint32_t)plain, &values, sizeof values);
    item->w = PX(40); item->h = PX(8);
    item = Focal_DL_writeCustom(&writer, (uint32_t)dims, &values, sizeof values);
    item->y = PX(14); item->w = PX(40); item->h = PX(8);
    scene_end(&writer, &scene, drawn);

    expect(can_dim(&scene, page), "a disabled drawer paints nothing");
    Focal_LayerGL_customEnable(plain, 1);
    expect(!can_dim(&scene, page), "a descendant's drawer that does not dim");
    expect(can_dim(&scene, beside), "another page's drawer does not matter");
    Focal_LayerGL_customEnable(plain, 0);
    expect(!can_dim(&scene, group), "a see-through layer shows what is under it");
    Focal_Layer_setFilter(&scene.tree, last, 1);
    expect(!can_dim(&scene, page), "a filter may read dimmed pixels");
    Focal_Layer_setFilter(&scene.tree, last, 0);
    expect(can_dim(&scene, page), "the page can dim again");

    Focal_LayerGL_customEnable(plain, 1);
    Focal_Layer_setDim(&scene.tree, root, 0.25f);
    Focal_Layer_setDim(&scene.tree, page, 0.2f);
    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    expect(batch.custom_count == 2 && batch.quads == 0, "the batch draws nothing over an item");
    expect(fabsf(batch.custom[1].frame.light - 0.6f) < 0.003f,
           "a custom frame carries the composed dim");
    Focal_LayerGL_customEnable(plain, 0);
    Focal_LayerGL_customEnable(dims, 0);
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST_MAIN()
