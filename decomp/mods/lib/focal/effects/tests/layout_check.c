#include "../../layer-layout/tests/layout_fixture.h"
#include "focal_effects_layout.h"

static void *effect_payload_allocate(uint32_t bytes) { return malloc(bytes); }

static void scene_effect_payloads(const void *props)
{
    (void)props;
    FOCAL_LAYER(CLAY_ID("effect-pane"),
        .layout = {.sizing = {CLAY_SIZING_FIXED(80), CLAY_SIZING_FIXED(40)}},
        .custom = {.customData = Focal_Effects_backdrop((Clay_Color){10, 20, 30, 128},
            (Clay_CornerRadius){12.125f, 2.25f, 7.5f, 16.875f}, 10, 2, 0.25f, 24, 0)}) {
        struct Focal_EffectsMeshVertex vertices[] = {
            {0, 0, 10, 20, 30, 255}, {10, 0, 40, 50, 60, 255}, {0, 10, 70, 80, 90, 255},
        };
        const uint16_t indices[] = {0, 1, 2};
        void *mesh = Focal_Effects_mesh(vertices, 3, indices, 3, FOCAL_EFFECTS_MESH_BACKDROP_MASK);
        memset(vertices, 0, sizeof vertices);
        CLAY(CLAY_ID("effect-mesh"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10)}},
            .custom = {.customData = mesh}}) {}
    }
}

UTEST(layer_layout, effect_writers_retain_material_and_local_mesh)
{
    expect_result = utest_result;
    setup(64);
    Focal_Effects_drawers = (struct Focal_EffectsDrawerIDs){.backdrop = 1, .mesh = 2};
    Focal_LayerLayout_setAllocator(&layout, effect_payload_allocate, free);
    const uint16_t page = add_layer(2, 0, 0, 100, 100);
    ASSERT_EQ(0, run(page, scene_effect_payloads, 0));
    const uint16_t pane = Focal_Layer_find(&tree, CLAY_ID("effect-pane").id);
    ASSERT_NE(FOCAL_LAYER_NONE, pane);
    ASSERT_EQ(3u, tree.layers[pane].model.content.count);
    const struct Focal_DLItem *item = item_of(pane, 0);
    ASSERT_EQ(FOCAL_DL_CUSTOM, FOCAL_DL_OP(item));
    EXPECT_EQ(1u, item->arg);
    struct Focal_EffectsBackdrop backdrop;
    ASSERT_EQ(sizeof backdrop, Focal_DL_customSize(item));
    memcpy(&backdrop, Focal_DL_customPayload(&arena, item), sizeof backdrop);
    EXPECT_EQ(24, backdrop.refraction);
    EXPECT_EQ(75u | (40u << 8) | (32u << 16), backdrop.param);
    EXPECT_EQ(12.125f, backdrop.radii[0]);
    EXPECT_EQ(FOCAL_DL_RECT, FOCAL_DL_OP(item_of(pane, 1)));
    item = item_of(pane, 2);
    ASSERT_EQ(FOCAL_DL_CUSTOM, FOCAL_DL_OP(item));
    EXPECT_EQ(2u, item->arg);
    struct Focal_EffectsMesh mesh;
    struct Focal_EffectsPackedMeshVertex vertex;
    const unsigned char *bytes = Focal_DL_customPayload(&arena, item);
    ASSERT_EQ(sizeof mesh + 3 * sizeof vertex + 3 * sizeof(uint16_t), Focal_DL_customSize(item));
    memcpy(&mesh, bytes, sizeof mesh);
    memcpy(&vertex, bytes + sizeof mesh + sizeof vertex, sizeof vertex);
    EXPECT_EQ(3u, mesh.vertex_count);
    EXPECT_EQ(FOCAL_EFFECTS_MESH_BACKDROP_MASK, mesh.flags);
    EXPECT_EQ(10 * FOCAL_DL_SUBPIXEL, vertex.x);
    EXPECT_EQ(40, vertex.r);
}

UTEST_MAIN()
