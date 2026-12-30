#include "scene.h"
#include "x70_gles.h"
#include "atlas.h"
#include "focal_software_renderer.h"
#include "utest.h"
#include <stdlib.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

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

struct Focal_LayerGLWorkload Focal_LayerGLWorkload;
static struct Focal_LayerGL batch;
static unsigned char gpu[FOCAL_LAYER_GL_ATLAS * FOCAL_LAYER_GL_ATLAS];
static unsigned int uploads, binds, unpack_alignment = 8;
void gles_bind_texture(unsigned int target, unsigned int texture)
{ CHECK(target == GL_TEXTURE_2D && texture == 17); ++binds; }
void gles_get_integer(unsigned int parameter, int *value)
{ CHECK(parameter == GL_UNPACK_ALIGNMENT); *value = (int)unpack_alignment; }
void gles_pixel_store(unsigned int parameter, unsigned int value)
{ CHECK(parameter == GL_UNPACK_ALIGNMENT); unpack_alignment = value; }
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y,
    int width, int height, unsigned int format, unsigned int type, const void *pixels)
{
    unsigned int index = batch.shapes_uploaded;
    int row;
    CHECK(target == GL_TEXTURE_2D && level == 0);
    CHECK(format == GL_ALPHA && type == GL_UNSIGNED_BYTE && unpack_alignment == 1);
    CHECK(index < batch.shape_count);
    CHECK(x == batch.shapes[index].x - 1 && y == batch.shapes[index].y - 1);
    CHECK(width == batch.shapes[index].radius + 2 && height == width);
    for (row = 0; row < height; ++row)
        memcpy(gpu + (y + row) * FOCAL_LAYER_GL_ATLAS + x,
               (const unsigned char *)pixels + row * width, (unsigned int)width);
    ++uploads;
}

/* One 128 px rounded rectangle, or border when width is set, in a root layer. */
static void build_box(unsigned int radius, unsigned int width, int box_width, int box_height)
{
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    scene_init(&scene);
    Focal_Layer_add(&scene.tree, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    if (width) {
        item = scene_item(&writer, FOCAL_DL_BORDER, 0, 0, 0, PX(box_width), PX(box_height),
                          RGBA(255, 255, 255, 255));
        item->arg = width * 0x01010101u;
        item->a = (uint8_t)radius;
        item->b = 0xfu;
    } else {
        item = scene_item(&writer, FOCAL_DL_RECT, 0, 0, 0, PX(box_width), PX(box_height),
                          RGBA(255, 255, 255, 255));
        item->arg = radius * 0x01010101u;
    }
    scene_end(&writer, &scene, 0);
    CHECK(Focal_LayerGL_build(&batch, &scene.tree, 512, 512, 0, 0) == 0);
}

static void build(unsigned int radius, unsigned int width)
{
    build_box(radius, width, 128, 128);
}

/* Frozen pre-optimization 16x16 float sampler: the pixel-parity oracle. */
static unsigned char reference(unsigned int radius, unsigned int width,
                                 unsigned int i, unsigned int j)
{
    float outer = (float)radius * (float)radius;
    float inner_radius = width ? (float)(radius - width) : 0;
    float inner = inner_radius * inner_radius;
    unsigned int sx, sy, covered = 0;
    for (sy = 0; sy < 16; ++sy) {
        float dy = (float)radius - ((float)j + ((float)sy + 0.5f) / 16.0f);
        for (sx = 0; sx < 16; ++sx) {
            float dx = (float)radius - ((float)i + ((float)sx + 0.5f) / 16.0f);
            float distance = dx * dx + dy * dy;
            if (distance <= outer && (!width || distance > inner)) ++covered;
        }
    }
    return (unsigned char)((covered * 255 + 128) / 256);
}

UTEST(layer_gl, shape_parity_cache_and_upload)
{
    check_result = utest_result;
    unsigned int radius, width, x, y, cases = 0, bytes = 0;
    /* A radius of half the side is a circle, including the inner border.
     * The old disk sampler remains an independent per-sample oracle. */
    radius = 64;
    for (width = 0; width <= radius; ++width) {
        Focal_LayerGL_init(&batch);
        build(radius, width);
        CHECK(batch.shape_count == 1);
        for (y = 0; y < radius; ++y)
            for (x = 0; x < radius; ++x)
                CHECK(batch.atlas[(batch.shapes[0].y + y) * FOCAL_LAYER_GL_ATLAS +
                                   batch.shapes[0].x + x] == reference(radius, width, x, y));
        for (x = 0; x < radius; ++x) {
            unsigned int left = batch.shapes[0].x, top = batch.shapes[0].y;
            CHECK(batch.atlas[(top - 1u) * FOCAL_LAYER_GL_ATLAS + left + x] == reference(radius, width, x, 0));
            CHECK(batch.atlas[(top + radius) * FOCAL_LAYER_GL_ATLAS + left + x] == reference(radius, width, x, radius - 1u));
            CHECK(batch.atlas[(top + x) * FOCAL_LAYER_GL_ATLAS + left - 1u] == reference(radius, width, 0, x));
            CHECK(batch.atlas[(top + x) * FOCAL_LAYER_GL_ATLAS + left + radius] == reference(radius, width, radius - 1u, x));
        }
        build(radius, width);
        CHECK(batch.shape_count == 1);
        ++cases;
    }
    CHECK(cases == 65);

    /* The same 40-texel cache size serves a continuous radius-26 corner
     * and a radius-40 capsule, without confusing their shapes. */
    Focal_LayerGL_init(&batch);
    build_box(26, 0, 240, 200);
    CHECK(batch.shape_count == 1 && batch.shapes[0].radius == 40);
    build_box(40, 0, 240, 80);
    CHECK(batch.shape_count == 2 && batch.shapes[1].radius == 40);
    CHECK(batch.vertices[2].x == 40 && batch.vertices[2].y == 40);
    for (y = 0; y < 40; ++y)
        for (x = 0; x < 40; ++x)
            CHECK(batch.atlas[(batch.shapes[1].y + y) * FOCAL_LAYER_GL_ATLAS +
                               batch.shapes[1].x + x] == reference(40, 0, x, y));
    build_box(80, 0, 240, 80);
    CHECK(batch.shape_count == 2); /* radius above half is the same capsule */

    /* An odd short side distinguishes just below half from above half. */
    Focal_LayerGL_init(&batch);
    build_box(40, 0, 240, 81);
    CHECK(batch.shape_count == 1 && batch.shapes[0].radius == 40);
    build_box(41, 0, 240, 81);
    CHECK(batch.shape_count == 2 && batch.shapes[1].radius == 40);
    CHECK(batch.shapes[0].kind != batch.shapes[1].kind);

    /* UIKit iOS 18.6, continuous radius 60 on a 280-point square. Edge
     * crossings were sampled at 2x from the native rendered view. The atlas
     * is 64 texels across the 92-pixel corner footprint. */
    {
        static const struct { unsigned int y, x; } native[] = {
            {2, 48}, {4, 40}, {6, 34}, {10, 27}, {15, 20},
            {20, 15}, {25, 11}, {30, 8}, {40, 4}, {50, 2}, {60, 1}
        };
        Focal_LayerGL_init(&batch);
        build_box(60, 0, 280, 280);
        CHECK(batch.shape_count == 1 && batch.shapes[0].radius == 64);
        CHECK(batch.vertices[0].x == 0 && batch.vertices[0].y == 0);
        CHECK(batch.vertices[2].x == 92 && batch.vertices[2].y == 92);
        for (unsigned int n = 0; n < sizeof native / sizeof native[0]; ++n) {
            unsigned int row = native[n].y * 64u / 92u;
            unsigned int edge = 0;
            while (edge < 64 && batch.atlas[(batch.shapes[0].y + row) * FOCAL_LAYER_GL_ATLAS +
                                           batch.shapes[0].x + edge] < 128) ++edge;
            int measured = (int)(edge * 92u / 64u);
            CHECK(measured >= (int)native[n].x - 3 && measured <= (int)native[n].x + 3);
        }
        build_box(60, 3, 280, 280);
        CHECK(batch.shape_count == 2);
        CHECK(batch.atlas[(batch.shapes[1].y + 63u) * FOCAL_LAYER_GL_ATLAS + batch.shapes[1].x] > 128);
        CHECK(batch.atlas[(batch.shapes[1].y + 63u) * FOCAL_LAYER_GL_ATLAS + batch.shapes[1].x + 8u] == 0);
    }

    Focal_LayerGL_init(&batch);
    batch.textures[0] = 17;
    /* Texture creation initially copies the solid tile and existing cells. */
    memcpy(gpu, batch.atlas, sizeof gpu);
    Focal_LayerGL_uploadShapes(&batch);
    CHECK(!uploads && !binds && unpack_alignment == 8);
    for (radius = 3; radius <= 15; radius += 4) {
        build(radius, 0);
        build(radius, 2);
        unsigned int extent = (radius * 152866u + 50000u) / 100000u;
        bytes += (extent + 2u) * (extent + 2u) * 2u;
    }
    Focal_LayerGL_uploadShapes(&batch);
    CHECK(uploads == 8 && binds == 1 && unpack_alignment == 8);
    CHECK(Focal_LayerGLWorkload.texture_bytes == bytes);
    CHECK(!memcmp(gpu, batch.atlas, sizeof gpu));
    build(7, 2);
    Focal_LayerGL_uploadShapes(&batch);
    CHECK(uploads == 8 && binds == 1);
    build(64, 0); /* Crosses the shelf boundary; copies the full-size cell. */
    Focal_LayerGL_uploadShapes(&batch);
    CHECK(uploads == 9 && binds == 2 && unpack_alignment == 8);
    CHECK(Focal_LayerGLWorkload.texture_bytes == bytes + 66 * 66);
    CHECK(!memcmp(gpu, batch.atlas, sizeof gpu));
    /* Recreating a context uploads the whole atlas once, including its cache. */
    batch.shapes_uploaded = batch.shape_count;
    Focal_LayerGL_uploadShapes(&batch);
    CHECK(uploads == 9 && binds == 2);
}

UTEST(layer_gl, animated_radii_reuse_shape_atlas)
{
    check_result = utest_result;
    Focal_LayerGL_init(&batch);
    batch.textures[0] = 17;
    const unsigned int solid = FOCAL_LAYER_GL_ATLAS + 1;
    memcpy(gpu, batch.atlas, sizeof gpu);
    unsigned int previous = 0, recycled = 0;
    for (unsigned int radius = 1; radius <= 60; ++radius) {
        build(radius, 2);
        if (batch.shape_count <= previous) ++recycled;
        previous = batch.shape_count;
        Focal_LayerGL_uploadShapes(&batch);
        EXPECT_EQ(batch.shape_count, batch.shapes_uploaded);
        EXPECT_EQ(0, memcmp(gpu, batch.atlas, sizeof gpu));
        EXPECT_EQ(255, batch.atlas[solid]);
        EXPECT_GT(batch.quads, 0u);
    }
    EXPECT_GT(recycled, 0u);
}

/* An enlarged cell must be filtered between texels like the GL shape atlas.
 * These are the actual UVs of the blue 180 px / radius-60 preview box. */
UTEST(layer_gl, large_corner_filtered_coverage)
{
    float u[90], v[90];
    unsigned char pixels[90 * 90 * 4];
    unsigned int x, y, fractional_from_solid = 0;
    check_result = utest_result;
    Focal_LayerGL_init(&batch);
    build_box(60, 0, 180, 180);
    CHECK(batch.shape_count == 1 && batch.shapes[0].radius == 64);
    CHECK(batch.vertices[2].x == 90 && batch.vertices[2].y == 90);
    for (x = 0; x < 90; ++x) {
        u[x] = (float)batch.shapes[0].x + ((float)x + 0.5f) * 64.0f / 90.0f;
        v[x] = (float)batch.shapes[0].y + ((float)x + 0.5f) * 64.0f / 90.0f;
    }
    CHECK(Focal_Software_draw(&batch, 0, 0, 0, pixels, 90, 90, 0) == 0);
    for (y = 0; y < 90; ++y)
        for (x = 0; x < 90; ++x) {
            unsigned int nearest = batch.atlas[(unsigned int)v[y] * FOCAL_LAYER_GL_ATLAS +
                                               (unsigned int)u[x]];
            unsigned int sample = pixels[(y * 90u + x) * 4u + 3u];
            if ((nearest == 0 || nearest == 255) && sample > 0 && sample < 255)
                ++fractional_from_solid;
        }
    CHECK(fractional_from_solid > 30);
}

static const unsigned char *software_vector_page(const struct x70_vectors *cache, unsigned int page)
{
    static const unsigned char rgba[] = {255, 137, 203, 255};
    (void)cache;
    return page == 0 ? rgba : 0;
}

UTEST(layer_gl, software_modulates_and_blends)
{
    static struct x70_glyphs glyphs;
    const struct x70_vectors vectors = {.page_size = 1, .format = X70_VECTORS_RGBA8};
    const struct x70_vector_atlases atlases = {{&vectors, 0}};
    const unsigned char clear[] = {20, 20, 20, 255};
    const unsigned char expected[] = {58, 52, 41, 255, 13, 11, 10, 255, 20, 20, 20, 255};
    unsigned char pixels[sizeof expected];

    Focal_LayerGL_init(&batch);
    glyphs.pages[0][0] = 111;
    batch.quads = batch.span_count = 2;
    batch.spans[0] = (struct Focal_LayerGLSpan){0, 1, 1, {0, 0, 1, 1}};
    batch.spans[1] = (struct Focal_LayerGLSpan){1, 1, FOCAL_LAYER_GL_VECTOR_TEXTURE, {1, 0, 2, 1}};
    for (unsigned int i = 0; i < 4; ++i) {
        batch.vertices[i] = (struct Focal_LayerGLVertex){
            .x = i == 1 || i == 2, .y = i >= 2,
            .u = i == 1 || i == 2, .v = i >= 2,
            .rgba = {150, 130, 92, 173},
        };
        /* Render an image with a negative horizontal scale. */
        batch.vertices[4 + i] = (struct Focal_LayerGLVertex){
            .x = 2 - batch.vertices[i].x, .y = batch.vertices[i].y, .rgba = {13, 20, 13, 255},
        };
    }
    ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, &atlases,
                                      software_vector_page, pixels, 3, 1, clear));
    EXPECT_EQ(0, memcmp(pixels, expected, sizeof pixels));
}

/* A gradient is one quad: its top corners in the item's color, its bottom
 * corners in arg's. */
UTEST(layer_gl, gradient_shades_top_to_bottom)
{
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    Focal_LayerGL_init(&batch);
    scene_init(&scene);
    Focal_Layer_add(&scene.tree, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    item = scene_item(&writer, FOCAL_DL_GRADIENT, 0, 0, 0, PX(40), PX(20), RGBA(92, 92, 94, 255));
    item->arg = RGBA(61, 61, 63, 200);
    scene_end(&writer, &scene, 0);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 512, 512, 0, 0));
    ASSERT_EQ(1u, batch.quads);
    EXPECT_EQ(1u, batch.shaded_spans[0]);
    for (unsigned int i = 0; i < 4; ++i) {
        const struct Focal_LayerGLVertex *v = &batch.vertices[i];
        const int bottom = v->y == 20;
        CHECK(v->rgba[0] == (bottom ? 61 : 92) && v->rgba[2] == (bottom ? 63 : 94));
        CHECK(v->rgba[3] == (bottom ? 200 : 255));
    }
}

/* An across gradient shades its left corners to its right ones, and the
 * software renderer blends between them as GL does. */
UTEST(layer_gl, gradient_shades_left_to_right)
{
    static struct x70_glyphs glyphs;
    const struct x70_vectors vectors = {.page_size = 1, .format = X70_VECTORS_RGBA8};
    const struct x70_vector_atlases atlases = {{&vectors, 0}};
    const unsigned char clear[] = {0, 0, 0, 255};
    unsigned char pixels[4 * 4];
    check_result = utest_result;
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    Focal_LayerGL_init(&batch);
    scene_init(&scene);
    Focal_Layer_add(&scene.tree, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    item = scene_item(&writer, FOCAL_DL_GRADIENT, 0, 0, 0, PX(4), PX(1), RGBA(0, 0, 255, 255));
    item->arg = RGBA(255, 0, 0, 255);
    item->c = FOCAL_DL_GRADIENT_ACROSS;
    scene_end(&writer, &scene, 0);
    ASSERT_EQ(0, Focal_LayerGL_build(&batch, &scene.tree, 512, 512, 0, 0));
    ASSERT_EQ(1u, batch.quads);
    for (unsigned int i = 0; i < 4; ++i) {
        const struct Focal_LayerGLVertex *v = &batch.vertices[i];
        const int right = v->x == 4;
        CHECK(v->rgba[0] == (right ? 255 : 0) && v->rgba[2] == (right ? 0 : 255));
    }
    ASSERT_EQ(0, Focal_Software_draw(&batch, &glyphs, &atlases,
                                      software_vector_page, pixels, 4, 1, clear));
    const unsigned char red[] = {32, 96, 159, 223};
    for (unsigned int x = 0; x < 4; ++x) {
        EXPECT_EQ(red[x], pixels[x * 4]);
        EXPECT_EQ(255 - red[x], pixels[x * 4 + 2]);
    }
}

/* The atlas keeps shapes across frames. Once a new one has no room, the
 * frame evicts every cell and is built again with only its own shapes. */
UTEST(layer_gl, full_shape_atlas_evicts)
{
    check_result = utest_result;
    Focal_LayerGL_init(&batch);
    batch.textures[0] = 17;
    for (unsigned int radius = 1; radius <= 3u * FOCAL_LAYER_GL_SHAPES; ++radius) {
        build(radius % FOCAL_LAYER_GL_RADIUS + 1u, 0);
        Focal_LayerGL_uploadShapes(&batch);
    }
    EXPECT_LE(batch.shape_count, (unsigned int)FOCAL_LAYER_GL_SHAPES);
    EXPECT_EQ(batch.shape_count, batch.shapes_uploaded);
}

static void *payload_allocate(unsigned int bytes) { return malloc(bytes); }

/* A frame of `count` rounded rectangles from `radius` up, with a custom
 * item's payload after them, or before them for `payload_first`. */
static int build_with_payload(unsigned int radius, unsigned int count, int payload_first)
{
    static const unsigned char payload[200] = {1};
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    scene_init(&scene);
    Focal_Layer_add(&scene.tree, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    for (unsigned int i = 0; i <= count; ++i) {
        if (i == (payload_first ? 0 : count)) {
            item = Focal_DL_writeCustom(&writer, 1, payload, sizeof payload);
            item->w = item->h = PX(16);
        }
        if (i == count) break;
        item = scene_item(&writer, FOCAL_DL_RECT, 0, 0, 0, PX(128), PX(128),
                          RGBA(255, 255, 255, 255));
        item->arg = (radius + i) * 0x01010101u;
    }
    scene_end(&writer, &scene, 0);
    return Focal_LayerGL_build(&batch, &scene.tree, 128, 128, 0, 0);
}

/* A full atlas and a payload that needs room can meet in one frame: the
 * frame gets both, whichever its items ask for first. */
UTEST(layer_gl, full_shape_atlas_and_a_new_payload_share_a_frame)
{
    check_result = utest_result;
    for (int payload_first = 0; payload_first < 2; ++payload_first) {
        Focal_LayerGL_init(&batch);
        Focal_LayerGL_setAllocator(&batch, payload_allocate, free);
        for (unsigned int radius = 1; radius <= FOCAL_LAYER_GL_SHAPES; ++radius) build(radius, 0);
        ASSERT_EQ((unsigned int)FOCAL_LAYER_GL_SHAPES, batch.shape_count);
        ASSERT_EQ(0u, batch.custom_payload_capacity);
        EXPECT_EQ(0, build_with_payload(FOCAL_LAYER_GL_SHAPES + 1u, 2, payload_first));
        EXPECT_EQ(2u, batch.shape_count);
        EXPECT_EQ(1u, batch.custom_count);
        EXPECT_EQ(200u, batch.custom[0].frame.payload_size);
        Focal_LayerGL_releaseStorage(&batch);
    }
}

/* More shapes than an empty atlas holds cannot be drawn: the build says so. */
UTEST(layer_gl, more_shapes_than_the_atlas_holds_fail_the_build)
{
    check_result = utest_result;
    Focal_LayerGL_init(&batch);
    Focal_LayerGL_setAllocator(&batch, payload_allocate, free);
    EXPECT_NE(0, build_with_payload(1, FOCAL_LAYER_GL_SHAPES + 1u, 1));
    Focal_LayerGL_releaseStorage(&batch);
}

UTEST_MAIN()
