#include "scene.h"
#include "x70_gles.h"
#include "utest.h"

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

/* These checks build only shadows: no glyphs, vectors or GL uploads. */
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
void gles_bind_texture(unsigned int target, unsigned int texture)
{ (void)target; (void)texture; }
void gles_get_integer(unsigned int parameter, int *value)
{ (void)parameter; *value = 0; }
void gles_pixel_store(unsigned int parameter, unsigned int value)
{ (void)parameter; (void)value; }
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y,
    int width, int height, unsigned int format, unsigned int type, const void *pixels)
{ (void)target; (void)level; (void)x; (void)y; (void)width; (void)height;
  (void)format; (void)type; (void)pixels; }

struct Focal_LayerGLWorkload Focal_LayerGLWorkload;
static struct Focal_LayerGL batch;

/* A root layer whose content is one shadow of `radius` px and `offset_y`
 * drop, around the box (x, y, w, h) in 1/8 pixel units. */
static void build_shadow(unsigned int radius, int offset_y, int x, int y, int w, int h)
{
    struct scene scene;
    struct Focal_DLWriter writer;
    struct Focal_DLItem *item;
    scene_init(&scene);
    Focal_Layer_add(&scene.tree, FOCAL_LAYER_NONE, 1, 0);
    scene_begin(&writer, &scene);
    item = scene_item(&writer, FOCAL_DL_SHADOW, 0, x, y, w, h, RGBA(0, 0, 0, 150));
    item->a = (uint8_t)radius;
    item->arg = (uint32_t)offset_y;
    scene_end(&writer, &scene, 0);
    Focal_LayerGL_init(&batch);
    CHECK(!Focal_LayerGL_build(&batch, &scene.tree, 720, 480, 0, 0));
    CHECK(batch.shape_count == 1);
}

/* The falloff tile's alpha `i` texels in from its outer edge, on its diagonal
 * plateau row (the edge profile). */
static unsigned int edge_alpha(unsigned int i)
{
    unsigned int f = batch.shapes[0].width;
    return batch.atlas[(batch.shapes[0].y + f + 1u) * FOCAL_LAYER_GL_ATLAS +
                       batch.shapes[0].x + i];
}

UTEST(layer_gl, shadow_blurred_box)
{
    check_result = utest_result;
    int min_x = 32767, min_y = 32767;
    unsigned int i, f;

    /* As a blurred box: a 28 px band each side of the edge, 8 px drop. */
    build_shadow(28, 8, PX(100), PX(50), PX(300), PX(150));
    /* Nine quads: corners, edges and the box's plateau. */
    CHECK(batch.quads == 9u);
    f = batch.shapes[0].width;
    CHECK(f == 28u);
    /* Nothing at the outer edge, half at the box's edge, full r inside. */
    CHECK(edge_alpha(0) < 8u);
    CHECK(edge_alpha(14) > 110u && edge_alpha(14) < 145u);
    CHECK(edge_alpha(27) > 247u);
    for (i = 1; i < f; ++i) CHECK(edge_alpha(i) >= edge_alpha(i - 1));
    /* The band starts 28 px outside the box, dropped 8 px. */
    for (i = 0; i < batch.quads * 4u; ++i) {
        if (batch.vertices[i].x < min_x) min_x = batch.vertices[i].x;
        if (batch.vertices[i].y < min_y) min_y = batch.vertices[i].y;
    }
    CHECK(min_x == 100 - 28);
    CHECK(min_y == 50 + 8 - 28);

    /* A box narrower than the band narrows it: no overlapping corners. */
    build_shadow(28, 0, PX(100), PX(50), PX(20), PX(150));
    CHECK(batch.shapes[0].width == 10u);
}

/* A blur wider than the atlas's largest cell keeps the cell's size and
 * stretches it over the band. */
UTEST(layer_gl, shadow_wider_than_cell)
{
    check_result = utest_result;
    build_shadow(100, 8, PX(100), PX(50), PX(400), PX(300));
    CHECK(batch.quads == 9u);
    CHECK(batch.shapes[0].radius <= FOCAL_LAYER_GL_RADIUS);
}

UTEST_MAIN()
