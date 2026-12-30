/* The software drawer one strip of rows at a time: strips stacked in row
 * order are the whole frame, byte for byte, for every kind of quad the batch
 * holds and every clear. */
#include "scene.h"
#include "focal_software_renderer.h"
#include "focal_software_rows.h"
#include "utest.h"

#include <stdlib.h>

enum { WIDTH = 320, HEIGHT = 240, IMAGE_ID = 5, IMAGE_SIZE = 16, PAGE_SIZE = 128 };

/* The vector cache's lookup, which lives with its GL upload on a camera. */
const struct x70_vector *x70_vectors_find_painted(const struct x70_vectors *v,
    unsigned int id, unsigned int height, unsigned int width, unsigned int paint_set)
{
    (void)width;
    for (unsigned int i = 0; v && i < v->count; ++i)
        if (v->entries[i].id == id && v->entries[i].height == height &&
            v->entries[i].paint_set == paint_set) return &v->entries[i];
    return 0;
}

struct Focal_LayerGLWorkload Focal_LayerGLWorkload;
static struct Focal_LayerGL batch;
static struct x70_glyphs glyphs;
static unsigned char vector_page[PAGE_SIZE * PAGE_SIZE * 4];
static struct x70_vectors vectors = {
    .count = 1, .page_size = PAGE_SIZE, .format = X70_VECTORS_RGBA8,
    .entries = {{.id = IMAGE_ID, .height = IMAGE_SIZE, .x = 4, .y = 4,
                 .w = IMAGE_SIZE, .h = IMAGE_SIZE}},
};
static const struct x70_vector_atlases atlases = {{&vectors, 0}};

static const unsigned char *page_pixels(const struct x70_vectors *cache, unsigned int page)
{
    return cache == &vectors && page == 0 ? vector_page : 0;
}

/* Antialiased coverage that differs in every row and column of a cell. */
static void add_glyph(unsigned int code, unsigned int size)
{
    unsigned char alpha[100 * 100];
    const unsigned int width = size * 3u / 5u;
    for (unsigned int y = 0; y < size; ++y)
        for (unsigned int x = 0; x < width; ++x)
            alpha[y * width + x] = (unsigned char)((x * 37u + y * 59u + code * 11u) % 256u);
    assert(x70_glyphs_write_begin(&glyphs));
    assert(!x70_glyphs_insert(&glyphs, code, size, alpha, width, size, 1, 2, width + 3u));
    x70_glyphs_write_end(&glyphs);
}

static void text(struct Focal_DLWriter *writer, const char *utf8, int x, int y,
                 unsigned int font, unsigned int size, uint32_t rgba)
{
    struct Focal_DLItem *item = Focal_DL_writeText(writer, utf8, (uint32_t)strlen(utf8));
    assert(item);
    item->x = (int16_t)x;
    item->y = (int16_t)y;
    item->w = PX(200);
    item->h = (int16_t)PX((int)size);
    item->a = (uint8_t)font;
    item->b = (uint8_t)size;
    item->rgba = rgba;
}

/* A page with every painting operation: an opaque or translucent ground,
 * rounded fills and borders, gradients both ways, a shadow, text unscaled,
 * emboldened and scaled, an image, and layers that clip, fade, scale and
 * reach past every screen edge. */
static void build_page(struct scene *scene, uint32_t ground)
{
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    uint16_t root, faded, scaled, masked;

    for (unsigned int i = 0; i < sizeof vector_page; ++i)
        vector_page[i] = (unsigned char)(i * 2654435761u >> 13);
    x70_glyphs_init(&glyphs, -1);
    for (const char *c = "FOCAL"; *c; ++c) {
        add_glyph((unsigned char)*c, 24);
        add_glyph((unsigned char)*c, 40);
    }

    scene_init(scene);
    root = Focal_Layer_add(&scene->tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&scene->tree, root, 0.0f, 0.0f, WIDTH, HEIGHT);
    faded = Focal_Layer_add(&scene->tree, root, 2, 0);
    Focal_Layer_setFrame(&scene->tree, faded, 150.0f, 30.0f, 160.0f, 120.0f);
    Focal_Layer_setOpacity(&scene->tree, faded, 0.6f);
    scaled = Focal_Layer_add(&scene->tree, root, 3, 0);
    Focal_Layer_setFrame(&scene->tree, scaled, 20.0f, 150.0f, 120.0f, 60.0f);
    Focal_Layer_setScale(&scene->tree, scaled, 1.5f, 1.25f, 0.0f, 0.0f);
    masked = Focal_Layer_add(&scene->tree, root, 4, FOCAL_LAYER_MASKS_TO_BOUNDS);
    Focal_Layer_setFrame(&scene->tree, masked, 200.0f, 170.0f, 90.0f, 50.0f);

    scene_begin(&writer, scene);
    if (ground >> 24)
        scene_item(&writer, FOCAL_DL_RECT, 0, 0, 0, PX(WIDTH), PX(HEIGHT), ground);
    item = scene_item(&writer, FOCAL_DL_SHADOW, 0, PX(16), PX(14), PX(110), PX(70),
                      RGBA(0, 0, 0, 160));
    item->a = 12;
    item->arg = 4;
    scene_item(&writer, FOCAL_DL_RECT, 0, PX(16), PX(14), PX(110), PX(70),
               RGBA(244, 196, 48, 255))->arg = 0x100c0812u;
    item = scene_item(&writer, FOCAL_DL_BORDER, 0, PX(16), PX(14), PX(110), PX(70),
                      RGBA(20, 60, 200, 190));
    item->arg = 0x02050304u;
    item->a = 12;
    item->b = 0xfu;
    scene_item(&writer, FOCAL_DL_RECT, 0, PX(60), PX(50), PX(120), PX(64),
               RGBA(200, 30, 60, 140))->arg = 0x18181818u;
    scene_item(&writer, FOCAL_DL_GRADIENT, 0, PX(4), PX(96), PX(130), PX(40),
               RGBA(255, 255, 255, 230))->arg = RGBA(30, 90, 30, 40);
    item = scene_item(&writer, FOCAL_DL_GRADIENT, 0, PX(140), PX(4), PX(170), PX(18),
                      RGBA(0, 0, 255, 255));
    item->arg = RGBA(255, 0, 0, 90);
    item->c = FOCAL_DL_GRADIENT_ACROSS;
    text(&writer, "FOCAL", PX(24), PX(34), 0, 24, RGBA(16, 18, 22, 255));
    text(&writer, "FOCAL", PX(8), PX(100), FOCAL_LAYER_GL_FONT_HEAVY, 40,
         RGBA(250, 250, 250, 200));
    /* Text the atlas holds at another size is scaled to its cell. */
    text(&writer, "CAL", PX(200), PX(60), 0, 31, RGBA(90, 220, 160, 255));
    item = scene_item(&writer, FOCAL_DL_IMAGE, 0, PX(250), PX(110), PX(56), PX(56), 0);
    item->arg = IMAGE_ID;
    item = scene_item(&writer, FOCAL_DL_IMAGE, 0, PX(100), PX(200), PX(IMAGE_SIZE), PX(IMAGE_SIZE),
                      RGBA(255, 120, 0, 180));
    item->arg = IMAGE_ID;
    /* Past the top, the bottom and both sides. */
    scene_item(&writer, FOCAL_DL_RECT, 0, PX(-30), PX(-40), PX(70), PX(60),
               RGBA(0, 180, 220, 120))->arg = 0x14141414u;
    scene_item(&writer, FOCAL_DL_RECT, 0, PX(280), PX(200), PX(90), PX(90),
               RGBA(120, 0, 220, 200))->arg = 0x20202020u;
    scene_end(&writer, scene, root);

    scene_begin(&writer, scene);
    scene_item(&writer, FOCAL_DL_RECT, 1, 0, 0, PX(160), PX(120), RGBA(40, 40, 50, 255))->arg =
        0x0a0a0a0au;
    text(&writer, "FOCAL", PX(10), PX(12), FOCAL_LAYER_GL_FONT_BOLD, 24, RGBA(255, 255, 255, 255));
    scene_end(&writer, scene, faded);

    scene_begin(&writer, scene);
    scene_item(&writer, FOCAL_DL_RECT, 0, 0, 0, PX(60), PX(30), RGBA(10, 200, 90, 220))->arg =
        0x08080808u;
    text(&writer, "LOCA", PX(4), PX(3), 0, 24, RGBA(0, 0, 0, 255));
    scene_end(&writer, scene, scaled);

    scene_begin(&writer, scene);
    scene_item(&writer, FOCAL_DL_RECT, 0, PX(-20), PX(-20), PX(140), PX(100),
               RGBA(230, 230, 60, 170))->arg = 0x30303030u;
    text(&writer, "FOCAL", PX(-6), PX(30), 0, 40, RGBA(30, 30, 30, 255));
    scene_end(&writer, scene, masked);

    Focal_LayerGL_init(&batch);
    assert(!Focal_LayerGL_build(&batch, &scene->tree, WIDTH, HEIGHT, &glyphs, &atlases));
}

static int draw_strips(unsigned char *pixels, int strip_rows, const unsigned char *clear)
{
    for (int first = 0; first < HEIGHT; first += strip_rows) {
        const int rows = first + strip_rows > HEIGHT ? HEIGHT - first : strip_rows;
        /* One reused buffer, as a display painted strip by strip has; what
         * the previous strip left in it must not show. */
        static unsigned char strip[WIDTH * HEIGHT * 4];
        const int rc = Focal_Software_drawRows(&batch, &glyphs, &atlases, page_pixels, strip,
                                               WIDTH, first, rows, clear);
        if (rc) return rc;
        memcpy(pixels + (size_t)first * WIDTH * 4u, strip, (size_t)rows * WIDTH * 4u);
    }
    return 0;
}

static void compare(int *utest_result, uint32_t ground, const unsigned char *clear)
{
    static const int strip_rows[] = {1, 7, 96, 100, HEIGHT};
    static unsigned char whole[WIDTH * HEIGHT * 4], stacked[sizeof whole];
    static struct scene scene;
    unsigned int partial = 0, kinds = 0;

    build_page(&scene, ground);
    /* The page has shape, glyph and image quads. */
    for (unsigned int i = 0; i < batch.span_count; ++i)
        kinds |= !batch.spans[i].texture ? 1u :
            batch.spans[i].texture < FOCAL_LAYER_GL_VECTOR_TEXTURE ? 2u : 4u;
    ASSERT_EQ(7u, kinds);
    ASSERT_GT(batch.quads, 60u);
    ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, &atlases, page_pixels, whole,
                                      WIDTH, HEIGHT, clear));
    for (size_t i = 3; i < sizeof whole; i += 4)
        partial += whole[i] && whole[i] != 255;
    /* Without an opaque ground or clear the frame keeps partial alpha, which
     * the drawer converts to straight alpha per strip. */
    if (ground >> 24 != 255 && (!clear || clear[3] != 255)) EXPECT_GT(partial, 1000u);
    else EXPECT_EQ(0u, partial);

    for (unsigned int i = 0; i < sizeof strip_rows / sizeof *strip_rows; ++i) {
        size_t differing = 0;
        memset(stacked, 0xa5, sizeof stacked);
        ASSERT_EQ(0, draw_strips(stacked, strip_rows[i], clear));
        for (size_t byte = 0; byte < sizeof whole; ++byte)
            differing += whole[byte] != stacked[byte];
        EXPECT_EQ(0u, (unsigned int)differing);
    }
}

UTEST(software_strips, stacked_strips_equal_the_frame_on_an_opaque_ground)
{
    compare(utest_result, RGBA(16, 18, 22, 255), 0);
}

UTEST(software_strips, stacked_strips_equal_the_frame_without_a_ground)
{
    compare(utest_result, 0, 0);
}

UTEST(software_strips, stacked_strips_equal_the_frame_over_an_opaque_clear)
{
    static const unsigned char clear[] = {16, 18, 22, 255};
    compare(utest_result, 0, clear);
}

UTEST(software_strips, stacked_strips_equal_the_frame_over_a_translucent_clear)
{
    static const unsigned char clear[] = {200, 40, 90, 120};
    compare(utest_result, 0, clear);
}

/* A strip is the frame's rows, not a frame of its own: the same rows drawn
 * as a frame of the strip's height hold the top of the page instead. */
UTEST(software_strips, a_strip_holds_its_own_rows)
{
    static unsigned char whole[WIDTH * HEIGHT * 4], strip[WIDTH * 40 * 4];
    static struct scene scene;
    build_page(&scene, RGBA(16, 18, 22, 255));
    ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, &atlases, page_pixels, whole,
                                      WIDTH, HEIGHT, 0));
    ASSERT_EQ(0, Focal_Software_drawRows(&batch, &glyphs, &atlases, page_pixels, strip,
                                          WIDTH, 120, 40, 0));
    EXPECT_EQ(0, memcmp(strip, whole + 120u * WIDTH * 4u, sizeof strip));
    EXPECT_NE(0, memcmp(strip, whole, sizeof strip));
}

UTEST(software_strips, refuses_rows_outside_a_frame)
{
    static unsigned char strip[WIDTH * 8 * 4];
    Focal_LayerGL_init(&batch);
    EXPECT_EQ(-1, Focal_Software_drawRows(&batch, 0, 0, 0, strip, WIDTH, -1, 8, 0));
    EXPECT_EQ(-1, Focal_Software_drawRows(&batch, 0, 0, 0, strip, WIDTH, 0, 0, 0));
    EXPECT_EQ(-1, Focal_Software_drawRows(&batch, 0, 0, 0, strip, WIDTH, 32760, 8, 0));
    EXPECT_EQ(0, Focal_Software_drawRows(&batch, 0, 0, 0, strip, WIDTH, 32759, 8, 0));
}

/* A quad that reaches the strip from so far above the screen that it has no
 * place in a vertex once moved is refused, not drawn wrong. */
UTEST(software_strips, refuses_a_quad_it_cannot_move)
{
    static unsigned char strip[16 * 8 * 4];
    Focal_LayerGL_init(&batch);
    batch.quads = batch.span_count = 1;
    batch.spans[0] = (struct Focal_LayerGLSpan){0, 1, 0, {0, 0, 16, 32767}};
    for (unsigned int i = 0; i < 4; ++i)
        batch.vertices[i] = (struct Focal_LayerGLVertex){
            .x = (short)(i == 1 || i == 2 ? 16 : 0), .y = (short)(i >= 2 ? 3000 : -32768),
            .u = 1, .v = 1, .rgba = {255, 255, 255, 255},
        };
    EXPECT_EQ(0, Focal_Software_drawRows(&batch, 0, 0, 0, strip, 16, 0, 8, 0));
    EXPECT_EQ(255, strip[3]);
    EXPECT_EQ(-3, Focal_Software_drawRows(&batch, 0, 0, 0, strip, 16, 8, 8, 0));
}

UTEST_MAIN()
