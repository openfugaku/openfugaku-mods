#include "effect_scene.h"
#include "focal_effects_refraction.h"
#include "focal_software_renderer.h"
#include "focal_software_effects.h"
#include "utest.h"

/* These checks build only rectangles/borders. */
const struct x70_glyph *x70_glyphs_find(const struct x70_glyphs *g,
    unsigned int code, unsigned int size) { (void)g; (void)code; (void)size; return 0; }
unsigned int x70_utf8_next(const char **text, const char *end) { *text = end; return 0; }
int x70_glyphs_advance(const struct x70_glyphs *cache, const struct x70_glyph *g, int tracking)
{ (void)cache; (void)g; (void)tracking; return 0; }
int x70_glyphs_measure(const struct x70_glyphs *g, const char *text,
    unsigned int length, unsigned int size, int tracking)
{ (void)g; (void)text; (void)length; (void)size; (void)tracking; return 0; }
const struct x70_vector *x70_vectors_find_painted(const struct x70_vectors *v,
    unsigned int id, unsigned int height, unsigned int width, unsigned int paint_set)
{ (void)v; (void)id; (void)height; (void)width; (void)paint_set; return 0; }
const struct x70_vector *x70_vectors_find(const struct x70_vectors *v,
    unsigned int id, unsigned int height)
{ return x70_vectors_find_painted(v, id, height, 0, 0); }

static struct Focal_LayerGL batch;
static void *software_test_allocate(unsigned int bytes) { return malloc(bytes); }
static void software_test_release(void *block) { free(block); }

static const unsigned char *software_vector_page(const struct x70_vectors *cache, unsigned int page)
{
    static const unsigned char rgba[] = {255, 137, 203, 255};
    (void)cache;
    return page == 0 ? rgba : 0;
}

UTEST(layer_gl, software_draw_mesh_and_effects)
{
    static struct x70_glyphs glyphs;
    const struct x70_vectors vectors = {.page_size = 1, .format = X70_VECTORS_RGBA8};
    const struct x70_vector_atlases atlases = {{&vectors, 0}};
    const unsigned char clear[] = {20, 20, 20, 255};
    unsigned char pixels[32 * 32 * 4];
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    const struct {
        struct Focal_EffectsMesh mesh;
        struct Focal_EffectsPackedMeshVertex vertices[3];
        uint16_t indices[3];
    } triangle = {
        {3, 3, 0}, {{0, 0, 220, 40, 40, 255}, {PX(24), 0, 220, 40, 40, 255}, {0, PX(24), 220, 40, 40, 255}},
        {0, 1, 2},
    };

    Focal_LayerGL_init(&batch);
    Focal_LayerGL_setAllocator(&batch, software_test_allocate, software_test_release);
    scene_init(&scene);
    ASSERT_EQ(0, Focal_Software_registerEffects());
    const uint16_t root = Focal_Layer_add(&scene.tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&scene.tree, root, 0, 0, 32, 32);
    const uint16_t card = Focal_Layer_add(&scene.tree, root, 2, 0);
    Focal_Layer_setFrame(&scene.tree, card, 4, 4, 24, 24);
    const uint16_t fg = Focal_Layer_add(&scene.tree, root, 3, 0);
    Focal_Layer_setFrame(&scene.tree, fg, 18, 6, 10, 10);
    ASSERT_EQ(0, Focal_Effects_foregroundBlur(&scene.tree, scene.layers[fg].model.id, 2.0f));

    scene_begin(&writer, &scene);
    item = scene_item(&writer, FOCAL_DL_RECT, 0, 0, 0, PX(32), PX(32), RGBA(30, 80, 180, 255));
    (void)item;
    scene_item(&writer, FOCAL_DL_SUBLAYER, 0, 0, 0, 0, 0, 0)->arg = card;
    scene_item(&writer, FOCAL_DL_SUBLAYER, 0, 0, 0, 0, 0, 0)->arg = fg;
    scene_end(&writer, &scene, root);

    scene_begin(&writer, &scene);
    const struct Focal_EffectsBackdrop material = {.param = 16u << 16 | 8u << 8};
    item = Focal_DL_writeCustom(&writer, Focal_Effects_drawers.backdrop, &material, sizeof material);
    item->w = item->h = PX(24);
    item = Focal_DL_writeCustom(&writer, Focal_Effects_drawers.mesh, &triangle,
        sizeof triangle.mesh + sizeof triangle.vertices + sizeof triangle.indices);
    item->w = item->h = PX(24);
    const struct Focal_EffectsCorner corner = {.radii = {6, 6, 6, 6}, .exponent = 2};
    ASSERT_EQ(0, Focal_Effects_cornerClip(&scene.tree, scene.layers[card].model.id, &corner));
    scene_end(&writer, &scene, card);

    scene_begin(&writer, &scene);
    scene_item(&writer, FOCAL_DL_RECT, 0, 0, 0, PX(10), PX(10), RGBA(240, 240, 240, 255));
    scene_end(&writer, &scene, fg);

    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 32, 32, 0, 0));
    ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, &atlases,
                                      software_vector_page, pixels, 32, 32, clear));
    /* Inside triangle at (10, 10), blurred fg at (23, 11), and outside card at (28, 28) */
    const unsigned int inside = (10u * 32u + 10u) * 4u;
    const unsigned int fg_px = (11u * 32u + 23u) * 4u;
    const unsigned int outside = (28u * 32u + 28u) * 4u;
    EXPECT_TRUE(pixels[inside] > 150 && pixels[inside + 2] < 100);
    EXPECT_TRUE(pixels[fg_px] > 150 && pixels[fg_px + 1] > 150 && pixels[fg_px + 2] > 150);
    EXPECT_TRUE(pixels[outside + 2] > 150 && pixels[outside] < 50);
    Focal_LayerGL_releaseStorage(&batch);
    Focal_Layer_remove(&scene.tree, 0);
}

UTEST(layer_gl, software_lens_curves_horizontal_sampling)
{
    static struct x70_glyphs glyphs;
    struct scene scene;
    struct Focal_DLWriter writer;
    unsigned char flat[32 * 32 * 4], lens[sizeof flat];
    Focal_LayerGL_init(&batch);
    Focal_LayerGL_setAllocator(&batch, software_test_allocate, software_test_release);
    scene_init(&scene);
    Focal_Layer_add(&scene.tree, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    struct Focal_DLItem *item = scene_item(&writer, FOCAL_DL_GRADIENT, 0, 0, 0,
        PX(32), PX(32), RGBA(0, 0, 0, 255));
    item->arg = RGBA(255, 0, 0, 255);
    item->c = FOCAL_DL_GRADIENT_ACROSS;
    scene_end(&writer, &scene, 0);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 32, 32, 0, 0));
    ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, 0, 0, flat, 32, 32, 0));
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        0, 1, FOCAL_LAYER_GL_CUSTOM_TEXTURE, {0, 0, 32, 32}};
    ASSERT_EQ(0, Focal_Software_registerEffects());
    struct Focal_EffectsBackdrop material = {.param = 16u << 16};
    batch.custom[0] = (struct Focal_LayerGLCommand){
        .id = (uint32_t)Focal_Effects_drawers.backdrop,
        .frame = {.box = {4, 4, 28, 28}, .scissor = {0, 0, 32, 32},
                  .x = 4, .y = 4, .scale_x = 1, .scale_y = 1, .local_width = 24, .local_height = 24,
                  .opacity = 1, .batch = &batch, .span = 1, .payload = &material, .payload_size = sizeof material}};
    ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, 0, 0, lens, 32, 32, 0));
    EXPECT_EQ(0, memcmp(flat, lens, sizeof flat));
    material.refraction = 8;
    for (int loss = 0; loss <= 50; loss += 50) {
        material.param = (16u << 16) | loss;
        ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, 0, 0, lens, 32, 32, 0));
        EXPECT_GT(lens[4 * (16 * 32 + 10)], lens[4 * (4 * 32 + 10)]);
        EXPECT_LT(lens[4 * (16 * 32 + 22)], lens[4 * (4 * 32 + 22)]);
        EXPECT_EQ(0, memcmp(flat, lens, 4 * 32 * 4));
    }
}

UTEST(refraction, measured_thumb_tracks)
{
    const short box[] = {0, 0, 59, 39};
    float dx, dy;
    Focal_LayerGL_refractionOffset(box, 0, 24, FOCAL_EFFECTS_THUMB_REFRACTION,
                                  29.5f, 19.5f + 3, &dx, &dy);
    EXPECT_EQ(0, dy);
    Focal_LayerGL_refractionOffset(box, 0, 24, FOCAL_EFFECTS_THUMB_REFRACTION,
                                  29.5f, 19.5f + 10.67f, &dx, &dy);
    EXPECT_LT(13.9f, 10.67f + dy);
    EXPECT_GT(14.1f, 10.67f + dy);
}

UTEST_MAIN()
