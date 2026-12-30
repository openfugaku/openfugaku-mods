#include "../../gl-renderer/tests/layer_fixture.h"
#include "effect_scene.h"

UTEST(layer_gl, custom_frame_receives_split_filter)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    uint16_t root, child;
    scene_init(&scene);
    scene_effects(&scene);
    root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    child = add(&scene, root, 7, 0);
    Focal_Layer_setPosition(&scene.tree, child, 10.0f, 3.0f);
    Focal_Layer_setScale(&scene.tree, child, 2.0f, 2.0f, 0.0f, 0.0f);
    Focal_Layer_setOpacity(&scene.tree, child, 0.5f);
    ASSERT_EQ(0, Focal_Effects_edgeFade(&scene.tree, scene.layers[child].model.id,
        &(struct Focal_EffectsEdgeFade){6, 0, 40, 1, 0}));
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
    const struct Focal_EffectsFadeProfile *profile = Focal_Effects_fadeProfile(f);
    ASSERT_TRUE(profile != NULL);
    EXPECT_EQ(1u, profile->count);
    expect(near(profile->fades[0].first, 3) && near(profile->fades[0].start, 12) &&
           profile->fades[0].axis == 1, "custom images receive the mapped edge mask");
    Focal_LayerGL_releaseStorage(&batch);
    Focal_Layer_remove(&scene.tree, 0);
}

UTEST(layer_gl, fractional_backdrop_reflects_corner_axes)
{
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    uint16_t child = add(&scene, root, 7, 0);
    Focal_Layer_setPosition(&scene.tree, child, 60.25f, 4.75f);
    Focal_Layer_setScale(&scene.tree, child, -1.5f, 0.75f, 0, 0);
    scene_begin(&writer, &scene);
    const struct Focal_EffectsBackdrop material = {.radii = {1.5f, 2, 3, 4}};
    struct Focal_DLItem *item = Focal_DL_writeCustom(&writer, 1, &material, sizeof material);
    item->x = PX(1); item->y = PX(2); item->w = PX(20); item->h = PX(14);
    scene_end(&writer, &scene, child);

    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    ASSERT_EQ(1u, batch.custom_count);
    const struct Focal_LayerGLCustomFrame frame = batch.custom[0].frame;
    struct Focal_EffectsBackdropFrame backdrop;
    ASSERT_EQ(0, Focal_Effects_resolveBackdrop(&frame, &backdrop));
    const float edges[4] = {28.75f, 6.25f, 58.75f, 16.75f};
    for (int i = 0; i < 4; ++i)
        EXPECT_TRUE(near(backdrop.box[i] + backdrop.edge_offset[i], edges[i]));
    EXPECT_TRUE(near(backdrop.corners.x[1], 2.25f));
    EXPECT_TRUE(near(backdrop.corners.y[1], 1.125f));
    EXPECT_TRUE(near(backdrop.corners.x[2], 6.0f));
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST(layer_gl, backdrop_bands_reuse_fill_geometry)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    const struct Focal_EffectsBackdrop begin = {
        .kind = FOCAL_EFFECTS_BACKDROP_GROUP, .refraction = 24, .param = 16u << 16 | 75u,
    };
    const struct Focal_EffectsBackdrop end = {.kind = FOCAL_EFFECTS_BACKDROP_END};
    struct Focal_DLItem *group = Focal_DL_writeCustom(&writer, 1, &begin, sizeof begin);
    group->w = PX(40); group->h = PX(30);
    fill(&writer, 0, PX(5), 0, PX(30), PX(5), paint);
    fill(&writer, 0, 0, PX(5), PX(40), PX(20), paint);
    group = Focal_DL_writeCustom(&writer, 1, &end, sizeof end);
    group->w = PX(40); group->h = PX(30);
    fill(&writer, 0, PX(5), 0, PX(30), PX(1), paint);
    scene_end(&writer, &scene, root);

    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    EXPECT_EQ(2u, batch.custom_count);
    EXPECT_EQ(3u, batch.quads);
    EXPECT_EQ(4u, batch.span_count);
    const struct Focal_LayerGLCustomFrame frame = batch.custom[0].frame;
    struct Focal_EffectsBackdropFrame backdrop;
    ASSERT_EQ(0, Focal_Effects_resolveBackdrop(&frame, &backdrop));
    EXPECT_EQ(24, backdrop.refraction);
    EXPECT_EQ(16u << 16 | 75u, backdrop.param);
    EXPECT_EQ(2, batch.spans[1].count);
    EXPECT_EQ(1, batch.spans[3].count);
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST(layer_gl, corner_clip_wraps_the_layer_and_maps_its_radii)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, FOCAL_LAYER_MASKS_TO_BOUNDS);
    Focal_Layer_setFrame(&scene.tree, root, 0, 0, 100, 100);
    const uint16_t item = add(&scene, root, 2, 0);
    Focal_Layer_setFrame(&scene.tree, item, 42, 60, 30, 20);
    Focal_Layer_setScale(&scene.tree, item, -1, 0.5f, 0, 0);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(30), PX(20), RGBA(255, 255, 255, 255));
    const struct Focal_EffectsCorner payload = {.radii = {4, 8, 12, 16}, .exponent = 1.5f};
    ASSERT_EQ(0, Focal_Effects_cornerClip(&scene.tree, scene.layers[item].model.id, &payload));
    scene_end(&writer, &scene, item);

    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    ASSERT_EQ(2u, batch.custom_count);
    ASSERT_EQ(3u, batch.span_count);
    EXPECT_EQ((uint32_t)Focal_Effects_drawers.corner, batch.custom[0].id);
    EXPECT_EQ((uint32_t)Focal_Effects_drawers.corner, batch.custom[1].id);
    EXPECT_FALSE(batch.custom[0].frame.layer_end);
    EXPECT_TRUE(batch.custom[1].frame.layer_end);
    const struct Focal_LayerGLCustomFrame frame = batch.custom[0].frame;
    struct Focal_LayerGLCornerClip corner;
    ASSERT_EQ(0, Focal_Effects_resolveCorner(&frame, &corner));
    EXPECT_TRUE(near(1.5f, corner.exponent));
    EXPECT_EQ(PX(8), corner.radii[0]);
    EXPECT_EQ(PX(4), corner.radii[1]);
    EXPECT_EQ(PX(16), corner.radii[2]);
    EXPECT_EQ(PX(12), corner.radii[3]);
    EXPECT_TRUE(near(0.5f, corner.scale_y));
    EXPECT_TRUE(near(12, corner.box[0]) && near(70, corner.box[3]));
    EXPECT_EQ(12, corner.clip[0]);
    EXPECT_EQ(70, corner.clip[3]);
    Focal_LayerGL_releaseStorage(&batch);
    Focal_Layer_remove(&scene.tree, 0);
}

UTEST(layer_gl, foreground_blur_isolates_pixels_and_uses_ancestor_clip)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, FOCAL_LAYER_MASKS_TO_BOUNDS);
    Focal_Layer_setFrame(&scene.tree, root, 2, 3, 70, 50);
    const uint16_t item = add(&scene, root, 2, FOCAL_LAYER_MASKS_TO_BOUNDS);
    Focal_Layer_setFrame(&scene.tree, item, 8, 9, 30, 20);
    Focal_Layer_setOpacity(&scene.tree, item, 0.5f);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(40), PX(30), RGBA(255, 255, 255, 255));
    scene_end(&writer, &scene, item);

    const uint16_t neighbor = add(&scene, root, 3, 0);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(8), PX(8), RGBA(255, 255, 255, 255));
    scene_end(&writer, &scene, neighbor);

    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    ASSERT_EQ(0u, batch.custom_count);
    EXPECT_EQ(128u, batch.vertices[0].rgba[3]);

    ASSERT_EQ(0, Focal_Effects_foregroundBlur(&scene.tree, scene.layers[item].model.id, 8));
    ASSERT_EQ(0, build(&scene, 100, 100));
    ASSERT_EQ(2u, batch.custom_count);
    ASSERT_EQ(4u, batch.span_count);
    EXPECT_EQ((uint32_t)Focal_Effects_drawers.blur, batch.custom[0].id);
    EXPECT_FALSE(batch.custom[0].frame.layer_end);
    EXPECT_EQ((uint32_t)Focal_Effects_drawers.blur, batch.custom[1].id);
    EXPECT_TRUE(batch.custom[1].frame.layer_end);
    EXPECT_TRUE(batch.custom[0].frame.payload == batch.custom[1].frame.payload);
    const struct Focal_LayerGLCustomFrame frame = batch.custom[0].frame;
    struct Focal_EffectsBlur blur;
    ASSERT_EQ(sizeof blur, frame.payload_size);
    memcpy(&blur, frame.payload, sizeof blur);
    EXPECT_TRUE(near(0.5f, blur.opacity));
    EXPECT_TRUE(near(8, blur.sigma_x));
    EXPECT_EQ(2, blur.clip[0]);
    EXPECT_EQ(53, blur.clip[3]);
    EXPECT_EQ(10, batch.spans[1].clip[0]);
    EXPECT_EQ(255u, batch.vertices[0].rgba[3]);
    EXPECT_EQ(255u, batch.vertices[4].rgba[3]);
    EXPECT_EQ(1u, batch.spans[3].count);
    Focal_Layer_remove(&scene.tree, 0);
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST(layer_gl, scroll_edge_fades_content_and_damages_on_style_change)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t viewport = add(&scene, root, 2, FOCAL_LAYER_MASKS_TO_BOUNDS);
    const uint16_t content = add(&scene, viewport, 3, FOCAL_LAYER_OPAQUE);
    const uint16_t overlay = add(&scene, viewport, 4, 0);
    Focal_Layer_setFrame(&scene.tree, viewport, 20, 10, 80, 80);
    Focal_Layer_setFrame(&scene.tree, content, 0, 0, 80, 130);
    Focal_Layer_setFrame(&scene.tree, overlay, 0, 0, 4, 4);
    Focal_Layer_setBoundsOrigin(&scene.tree, content, 0, 10);
    scene_begin(&writer, &scene);
    fill(&writer, 1, 0, 0, PX(80), PX(80), paint);
    scene_end(&writer, &scene, content);
    scene_begin(&writer, &scene);
    fill(&writer, 0, 0, 0, PX(4), PX(4), paint);
    scene_end(&writer, &scene, overlay);
    Focal_LayerTree_drawn(&scene.tree, 100, 100);

    ASSERT_EQ(0, Focal_Effects_edgeFade(&scene.tree, scene.layers[content].model.id,
        &(struct Focal_EffectsEdgeFade){20, 20, 80, 1, 0}));
    struct FM_Rect damage[2];
    expect(Focal_LayerTree_damage(&scene.tree, 100, 100, damage, 0, 2) == 1,
        "changing only a fade damages the viewport");
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 100, 100), "builds fade quads");
    const struct Focal_LayerGLVertex *v = batch.vertices;
    expect(batch.quads == 10 && batch.cover_count == 0, "each fade adds four segments and no opaque cover");
    unsigned int shaded = 0;
    for (unsigned int i = 0; i < batch.span_count; ++i)
        if (batch.spans[i].count && batch.spans[i].first == 0)
            shaded = batch.shaded_spans[i / 32u] & (1u << (i % 32u));
    expect(shaded, "the span containing the first fade quad can have varying corner alpha");
    expect(v[0].y == 10 && v[0].rgba[3] == 0 && v[2].y == 15 && v[2].rgba[3] == 88,
        "the leading ramp is anchored in the viewport and follows the CSS stops");
    expect(v[18].y == 70 && v[18].rgba[3] == 200 && v[34].y == 90 && v[34].rgba[3] == 0,
        "the trailing ramp fades to transparent at the viewport edge");
    expect(v[36].rgba[3] == 200, "a fixed overlay is outside the faded content subtree");

    ASSERT_EQ(0, Focal_Effects_edgeFade(&scene.tree, scene.layers[content].model.id,
        &(struct Focal_EffectsEdgeFade){20, 0, 80, 0.5f, 1}));
    expect(!build(&scene, 100, 100), "builds a one-sided horizontal fade");
    expect(batch.quads == 6 && v[0].x == 20 && v[0].rgba[3] == 100 &&
        v[18].x == 100 && v[18].rgba[3] == 200,
        "half strength leaves half the leading alpha while the trailing edge is clear");
    ASSERT_EQ(0, Focal_Effects_edgeFade(&scene.tree, scene.layers[content].model.id, 0));
    ASSERT_EQ(0, build(&scene, 100, 100));
    EXPECT_EQ(0u, batch.shaded_spans[0]);
    EXPECT_TRUE(batch.custom_payloads == 0);
    EXPECT_EQ(0u, batch.custom_count);
    Focal_Layer_remove(&scene.tree, 0);
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST(layer_gl, scroll_edge_preserves_atlas_image_crop)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    ASSERT_EQ(0, Focal_Effects_edgeFade(&scene.tree, scene.layers[root].model.id,
        &(struct Focal_EffectsEdgeFade){20, 0, 40, 1, 0}));
    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_IMAGE, 0, 0, 0, PX(20), PX(40), 0)->arg = 42;
    scene_end(&writer, &scene, root);
    Focal_LayerGL_init(&batch);
    expect(!build(&scene, 50, 50) && batch.image_count == 1 && batch.quads == 5,
        "an unresolved image reserves a span for all mask slices");
    static const struct x70_vectors cache = {.count = 1, .entries = {{
        .id = 42, .height = 40, .width = 20, .x = 10, .y = 20, .w = 10, .h = 32,
        .canvas_w = 20, .canvas_h = 40, .origin_x = 3, .origin_y = 3,
    }}};
    const struct x70_vector_atlases atlases = {.cache = {&cache}};
    expect(!Focal_LayerGL_resolveImages(&batch, &atlases), "resolves all slices to the same atlas cell");
    const struct Focal_LayerGLVertex *v = batch.vertices;
    expect(v[0].x == 3 && v[0].y == 3 && v[0].u == 10 && v[0].v == 20 && v[0].rgba[3] == 67,
        "clips the first slice while preserving interpolated opacity and atlas origin");
    expect(v[18].x == 13 && v[18].y == 35 && v[18].u == 20 && v[18].v == 52 && v[18].rgba[3] == 255,
        "the last slice reaches the bottom of the cropped artwork");
    Focal_Layer_remove(&scene.tree, 0);
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST(layer_gl, mesh_batch_with_edge_fade)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct {
        struct Focal_EffectsMesh header;
        struct Focal_EffectsPackedMeshVertex vertices[3];
        uint16_t indices[3];
    } triangle = {
        {3, 3, 0}, {{0, 0, 255, 0, 0, 255}, {PX(40), 0, 0, 255, 0, 255}, {0, PX(40), 0, 0, 255, 255}},
        {0, 1, 2},
    };
    const uint32_t triangle_size = sizeof triangle.header + sizeof triangle.vertices + sizeof triangle.indices;
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t viewport = add(&scene, root, 2, FOCAL_LAYER_MASKS_TO_BOUNDS);
    const uint16_t content = add(&scene, viewport, 3, 0);
    Focal_Layer_setFrame(&scene.tree, viewport, 10, 10, 80, 80);
    Focal_Layer_setFrame(&scene.tree, content, 0, 0, 80, 120);
    ASSERT_EQ(0, Focal_Effects_edgeFade(&scene.tree, scene.layers[content].model.id,
        &(struct Focal_EffectsEdgeFade){16, 16, 80, 1.0f, 0}));

    scene_begin(&writer, &scene);
    struct Focal_DLItem *mesh = Focal_DL_writeCustom(&writer, 3, &triangle, triangle_size);
    mesh->w = mesh->h = PX(40);
    triangle.header.flags = FOCAL_EFFECTS_MESH_BACKDROP_MASK;
    mesh = Focal_DL_writeCustom(&writer, 3, &triangle, triangle_size);
    mesh->w = mesh->h = PX(40);
    scene_end(&writer, &scene, content);

    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    ASSERT_EQ(2u, batch.custom_count);
    ASSERT_EQ(2u, batch.span_count);
    const struct Focal_EffectsFadeProfile *profile = Focal_Effects_fadeProfile(&batch.custom[0].frame);
    ASSERT_TRUE(profile != NULL);
    EXPECT_EQ(1u, profile->count);
    const struct Focal_LayerGLCustomFrame regular = batch.custom[0].frame;
    const struct Focal_LayerGLCustomFrame mask = batch.custom[1].frame;
    static struct Focal_LayerGLVertex mesh_vertices[FOCAL_EFFECTS_MESH_VERTICES];
    static unsigned short mesh_indices[FOCAL_EFFECTS_MESH_INDICES];
    struct Focal_EffectsMeshGeometry geometry = {.vertices = mesh_vertices, .indices = mesh_indices};
    ASSERT_EQ(0, Focal_Effects_meshGeometry(&regular, &geometry));
    EXPECT_GT(geometry.vertex_count, 3u);
    ASSERT_EQ(0, Focal_Effects_meshGeometry(&mask, &geometry));
    EXPECT_EQ(3u, geometry.vertex_count);
    EXPECT_EQ(255u, geometry.vertices[0].rgba[3]);
    Focal_LayerGL_releaseStorage(&batch);
    Focal_Layer_remove(&scene.tree, 0);
}

UTEST(layer_gl, foreground_blur_opaque_layer_records_no_cover)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t blurred = add(&scene, root, 2, FOCAL_LAYER_OPAQUE);
    Focal_Layer_setFrame(&scene.tree, blurred, 10, 10, 60, 40);
    ASSERT_EQ(0, Focal_Effects_foregroundBlur(&scene.tree, scene.layers[blurred].model.id, 6.0f));
    Focal_Layer_setOpacity(&scene.tree, blurred, 0.8f);
    scene_begin(&writer, &scene);
    fill(&writer, 1, 0, 0, PX(60), PX(40), RGBA(240, 180, 40, 255));
    scene_end(&writer, &scene, blurred);

    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    EXPECT_EQ(0u, batch.cover_count);

    Focal_Layer_setOpacity(&scene.tree, blurred, 1.0f);
    ASSERT_EQ(0, build(&scene, 100, 100));
    EXPECT_EQ(0u, batch.cover_count);
    Focal_Layer_remove(&scene.tree, 0);
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST(layer_gl, mesh_culls_offscreen_clamps_subpixels_and_subdivides_edge_fade)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct {
        struct Focal_EffectsMesh header;
        struct Focal_EffectsPackedMeshVertex vertices[3];
        uint16_t indices[3];
    } triangle = {
        {3, 3, 0}, {{0, 0, 255, 255, 255, 255}, {PX(40), 0, 255, 255, 255, 255},
                    {0, PX(40), 255, 255, 255, 255}}, {0, 1, 2},
    };
    const uint32_t size = sizeof triangle.header + sizeof triangle.vertices + sizeof triangle.indices;
    static struct Focal_LayerGLVertex mesh_vertices[FOCAL_EFFECTS_MESH_VERTICES];
    static unsigned short mesh_indices[FOCAL_EFFECTS_MESH_INDICES];
    struct Focal_EffectsMeshGeometry geometry = {.vertices = mesh_vertices, .indices = mesh_indices};
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t off = add(&scene, root, 2, 0);
    Focal_Layer_setPosition(&scene.tree, off, 5000.0f, 0.0f);
    scene_begin(&writer, &scene);
    ASSERT_TRUE(Focal_DL_writeCustom(&writer, 3, &triangle, size) != 0);
    scene_end(&writer, &scene, off);

    Focal_LayerGL_init(&batch);
    ASSERT_EQ(0, build(&scene, 100, 100));
    struct Focal_LayerGLCustomFrame frame = batch.custom[0].frame;
    ASSERT_EQ(0, Focal_Effects_meshGeometry(&frame, &geometry));
    EXPECT_EQ(0u, geometry.vertex_count);
    EXPECT_EQ(0u, geometry.index_count);

    /* Partially visible mesh extending past +4095.875px clamps instead of wrapping. */
    Focal_Layer_setPosition(&scene.tree, off, 0.0f, 0.0f);
    triangle.vertices[1].x = PX(500);
    Focal_Layer_setScale(&scene.tree, off, 10.0f, 1.0f, 0.0f, 0.0f);
    scene_begin(&writer, &scene);
    ASSERT_TRUE(Focal_DL_writeCustom(&writer, 3, &triangle, size) != 0);
    scene_end(&writer, &scene, off);
    ASSERT_EQ(0, build(&scene, 100, 100));
    frame = batch.custom[0].frame;
    ASSERT_EQ(0, Focal_Effects_meshGeometry(&frame, &geometry));
    ASSERT_EQ(3u, geometry.vertex_count);
    EXPECT_EQ(32767, geometry.vertices[1].x);

    /* Non-composited edge fade subdivides crossing mesh triangles along fade stops. */
    scene_init(&scene);
    scene_effects(&scene);
    const uint16_t root2 = add(&scene, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t faded = add(&scene, root2, 2, 0);
    Focal_Layer_setFrame(&scene.tree, faded, 0, 0, 80, 80);
    ASSERT_EQ(0, Focal_Effects_edgeFade(&scene.tree, scene.layers[faded].model.id,
        &(struct Focal_EffectsEdgeFade){32, 0, 80, 1.0f, 0}));
    scene_begin(&writer, &scene);
    triangle.vertices[1].x = PX(60);
    triangle.vertices[2].y = PX(64);
    ASSERT_TRUE(Focal_DL_writeCustom(&writer, 3, &triangle, size) != 0);
    scene_end(&writer, &scene, faded);
    ASSERT_EQ(0, build(&scene, 100, 100));
    frame = batch.custom[0].frame;
    ASSERT_EQ(0, Focal_Effects_meshGeometry(&frame, &geometry));
    EXPECT_TRUE(geometry.index_count > 3u);
    Focal_LayerGL_releaseStorage(&batch);
    Focal_Layer_remove(&scene.tree, 0);
}

UTEST_MAIN()
