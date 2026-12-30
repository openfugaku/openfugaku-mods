#include "api.h"
#include "focal_layer_gl.h"
#include "focal_layer_gl_occlusion.h"
#include "../custom.h"
#include "fm_gl_display.h"
#include "x70_gles.h"
#include "utest.h"

#include <string.h>
#include <stdlib.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

enum { WIDTH = 64, HEIGHT = 64, PAINT_RUNS = 3 };
static struct Focal_LayerGL batch;
static unsigned int draw_elements_calls;
static struct FM_Rect viewport;
static float projection[4];
static struct FM_Rect scissors[128];
static unsigned int scissor_count;
static unsigned int command_order, upload_order, clear_order, draw_order;
static float clear_alpha;
static struct FM_Rect clear_scissor;
static unsigned int bound_texture, drawn_textures[128];
static unsigned int next_texture, page_allocations, glyph_uploads;
#if FM_GRAPHICS_POOL_UNCACHED
static unsigned int pauses;
static unsigned char received_page[X70_GLYPHS_PAGE * X70_GLYPHS_PAGE]; /* full-width uploads, in place */
#endif
static int live_textures, live_fbos, live_buffers;
static unsigned int unscissored_draws, copy_calls;
static struct FM_Rect last_copy;
static unsigned int bound_fbo;

static struct {
    unsigned int framebuffer;
    struct FM_Rect viewport, scissor;
    float projection_left, projection_top;
} drawn_targets[128];
static int allow_anisotropic_scale;
static unsigned int uploaded_texture[4], uploaded_y[4], uploaded_height[4];
static unsigned int uploaded_x[4], uploaded_width[4];
static unsigned char uploaded_pixels[4][4096];
static float texture_scale, drawn_scales[128];
static unsigned int active_unit, client_unit;
static unsigned int texture_enabled[2], texcoord_enabled[2], clip_enabled[2];
static unsigned int color_mask = 15, blend_equation = 0x8006u, scissor_enabled, dither_enabled;
static unsigned int unpack_alignment = 4;
static int verify_custom_state, verify_next_quad;
static struct x70_glyphs test_glyphs;

void Focal_LayerGL_uploadShapes(struct Focal_LayerGL *value)
{
    (void)value;
}

void gles_active_texture(unsigned int texture) { active_unit = texture - GL_TEXTURE0; }
void gles_get_integer(unsigned int parameter, int *output) { (void)parameter; *output = 2; }
void gles_pixel_store(unsigned int parameter, unsigned int alignment)
{ if (parameter == GL_UNPACK_ALIGNMENT) unpack_alignment = alignment; }
void gles_color_mask(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{ color_mask = (!!r) | (!!g << 1) | (!!b << 2) | (!!a << 3); }
void gles_blend_equation(unsigned int mode) { blend_equation = mode; }
void gles_shade_model(unsigned int model) { (void)model; }
void gles_gen_textures(int count, unsigned int *textures)
{
    int i;
    for (i = 0; i < count; ++i) {
        textures[i] = ++next_texture;
        ++live_textures;
    }
}
void gles_delete_textures(int count, const unsigned int *textures)
{
    for (int i = 0; i < count; ++i)
        if (textures[i]) --live_textures;
}
void gles_bind_texture(unsigned int target, unsigned int texture)
{ (void)target; bound_texture = texture; }
void gles_tex_parameter_integer_scalar(unsigned int target,
    unsigned int parameter, int value)
{ (void)target; (void)parameter; (void)value; }
void gles_tex_image2d(unsigned int target, int level, int internal_format,
    int width, int height, int border, unsigned int format,
    unsigned int type, const void *pixels)
{
    (void)target; (void)level; (void)internal_format;
    if (bound_texture == batch.textures[2] &&
        width == (int)X70_GLYPHS_PAGE && height == (int)X70_GLYPHS_PAGE)
        ++page_allocations;
    (void)height; (void)border; (void)format; (void)type; (void)pixels;
}
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y,
    int width, int height, unsigned int format, unsigned int type,
    const void *pixels)
{
    (void)target; (void)level;
    if (glyph_uploads < sizeof uploaded_y / sizeof uploaded_y[0]) {
        uploaded_texture[glyph_uploads] = bound_texture;
        uploaded_x[glyph_uploads] = (unsigned int)x;
        uploaded_width[glyph_uploads] = (unsigned int)width;
        uploaded_y[glyph_uploads] = (unsigned int)y;
        uploaded_height[glyph_uploads] = (unsigned int)height;
        if ((unsigned int)(width * height) <= sizeof uploaded_pixels[0])
            memcpy(uploaded_pixels[glyph_uploads], pixels, (size_t)(width * height));
    }
    ++glyph_uploads;
#if FM_GRAPHICS_POOL_UNCACHED
    if (!x && width == X70_GLYPHS_PAGE)
        memcpy(received_page + y * X70_GLYPHS_PAGE, pixels, (size_t)(width * height));
#endif
    (void)format; (void)type; (void)pixels;
}
void gles_gen_buffers(int count, unsigned int *buffers)
{
    int i;
    for (i = 0; i < count; ++i) {
        buffers[i] = ++next_texture;
        ++live_buffers;
    }
}
void gles_delete_buffers(int count, const unsigned int *buffers)
{
    for (int i = 0; i < count; ++i)
        if (buffers[i]) --live_buffers;
}
void gles_bind_buffer(unsigned int target, unsigned int buffer)
{ (void)target; (void)buffer; }
static unsigned int track_quad_buffers, quad_storage_calls, largest_quad_index;
static size_t quad_vertex_bytes, quad_index_bytes;

void gles_buffer_data(unsigned int target, size_t size, const void *data,
    unsigned int usage)
{
    if (track_quad_buffers) {
        ++quad_storage_calls;
        if (target == GL_ARRAY_BUFFER) quad_vertex_bytes = size;
        if (target == GL_ELEMENT_ARRAY_BUFFER) quad_index_bytes = size;
    }
    (void)data; (void)usage;
}
void gles_buffer_sub_data(unsigned int target, size_t offset, size_t size,
    const void *data)
{
    if (track_quad_buffers) {
        if (target == GL_ARRAY_BUFFER) CHECK(offset + size <= quad_vertex_bytes);
        if (target == GL_ELEMENT_ARRAY_BUFFER) {
            CHECK(offset + size <= quad_index_bytes);
            const unsigned short *indices = data;
            for (size_t i = 0; i < size / sizeof *indices; ++i)
                if (indices[i] > largest_quad_index) largest_quad_index = indices[i];
        }
    }
    (void)target; (void)offset; (void)size; (void)data;
    upload_order = ++command_order;
}
#ifdef FOCAL_TEST_DRAW_IMAGE
static float image_pieces[2][8];
static unsigned int image_piece_count;
static const float *image_positions;
static unsigned int allocations, allocation_limit;
static void *allocate_block(unsigned int bytes)
{
    if (allocation_limit && bytes > allocation_limit) return 0;
    ++allocations;
    return malloc(bytes);
}
static void free_block(void *block) { --allocations; free(block); }
#endif

void gles_vertex_pointer(int size, unsigned int type, int stride,
    const void *pointer)
{
#ifdef FOCAL_TEST_DRAW_IMAGE
    image_positions = type == GL_FLOAT && !stride ? pointer : 0;
#endif
    (void)size; (void)type; (void)stride; (void)pointer;
}
void gles_tex_coord_pointer(int size, unsigned int type, int stride,
    const void *pointer)
{ (void)size; (void)type; (void)stride; (void)pointer; }
void gles_color_pointer(int size, unsigned int type, int stride,
    const void *pointer)
{ (void)size; (void)type; (void)stride; (void)pointer; }
void gles_enable_client_state(unsigned int state)
{ if (state == GL_TEXTURE_COORD_ARRAY && client_unit < 2) texcoord_enabled[client_unit] = 1; }
void gles_disable_client_state(unsigned int state)
{ if (state == GL_TEXTURE_COORD_ARRAY && client_unit < 2) texcoord_enabled[client_unit] = 0; }
void gles_enable(unsigned int capability)
{
    if (capability == GL_TEXTURE_2D && active_unit < 2) texture_enabled[active_unit] = 1;
    if (capability == GL_SCISSOR_TEST) scissor_enabled = 1;
    if (capability == 0x0bd0u) dither_enabled = 1;
    if (capability >= 0x3000u && capability < 0x3002u) clip_enabled[capability - 0x3000u] = 1;
}
void gles_disable(unsigned int capability)
{
    if (capability == GL_TEXTURE_2D && active_unit < 2) texture_enabled[active_unit] = 0;
    if (capability == GL_SCISSOR_TEST) scissor_enabled = 0;
    if (capability == 0x0bd0u) dither_enabled = 0;
    if (capability >= 0x3000u && capability < 0x3002u) clip_enabled[capability - 0x3000u] = 0;
}
void gles_blend_func_separate(unsigned int src_rgb, unsigned int dst_rgb,
    unsigned int src_alpha, unsigned int dst_alpha)
{
    (void)src_rgb; (void)dst_rgb; (void)src_alpha; (void)dst_alpha;
}
void gles_client_active_texture(unsigned int texture) { client_unit = texture - GL_TEXTURE0; }
void gles_tex_env_integer_scalar(unsigned int target, unsigned int name,
    int value)
{ (void)target; (void)name; (void)value; }
void gles_tex_env_scalar(unsigned int target, unsigned int name, float value)
{ (void)target; (void)name; (void)value; }
void gles_tex_env_vector(unsigned int target, unsigned int name,
    const float *values)
{ (void)target; (void)name; (void)values; }
void gles_tex_env_integer_vector(unsigned int target, unsigned int name,
    const int *values)
{ (void)target; (void)name; (void)values; }
void gles_viewport(int x, int y, int width, int height)
{ viewport = (struct FM_Rect){x, y, x + width, y + height}; }
void gles_matrix_mode(unsigned int mode) { (void)mode; }
void gles_load_identity(void) {}
void gles_ortho_float(float left, float right, float bottom, float top,
    float near_value, float far_value)
{
    projection[0] = left;
    projection[1] = right;
    projection[2] = bottom;
    projection[3] = top;
    (void)near_value; (void)far_value;
}
void gles_scale_float(float x, float y, float z)
{
    if (!allow_anisotropic_scale) CHECK(x == y);
    (void)z;
    texture_scale = x;
}
void gles_translate_float(float x, float y, float z)
{ (void)x; (void)y; (void)z; }
void gles_draw_arrays(unsigned int mode, int first, int count)
{
#ifdef FOCAL_TEST_DRAW_IMAGE
    if (image_positions && mode == GL_TRIANGLE_STRIP && !first && count == 4 &&
        image_piece_count < 2)
        memcpy(image_pieces[image_piece_count++], image_positions, sizeof image_pieces[0]);
#endif
    (void)mode; (void)first; (void)count;
}
void gles_gen_framebuffers(int count, unsigned int *framebuffers)
{
    for (int i = 0; i < count; ++i) {
        framebuffers[i] = ++next_texture;
        ++live_fbos;
    }
}
void gles_delete_framebuffers(int count, const unsigned int *framebuffers)
{
    for (int i = 0; i < count; ++i)
        if (framebuffers[i]) --live_fbos;
}
void gles_bind_framebuffer(unsigned int target, unsigned int framebuffer)
{ (void)target; bound_fbo = framebuffer; }
void gles_framebuffer_texture2d(unsigned int target, unsigned int attachment,
    unsigned int texture_target, unsigned int texture, int level)
{ (void)target; (void)attachment; (void)texture_target; (void)texture; (void)level; }
unsigned int gles_check_framebuffer_status(unsigned int target)
{ (void)target; return GL_FRAMEBUFFER_COMPLETE; }
void gles_copy_tex_sub_image2d(unsigned int target, int level, int x_offset,
    int y_offset, int x, int y, int width, int height)
{
    (void)target; (void)level; (void)x_offset; (void)y_offset;
    ++copy_calls;
    last_copy = (struct FM_Rect){x, y, x + width, y + height};
}
void gles_color4_float(float red, float green, float blue, float alpha)
{ (void)red; (void)green; (void)blue; (void)alpha; }
void gles_clear_color_float(float red, float green, float blue, float alpha)
{
    CHECK(red == 0 && green == 0 && blue == 0);
    clear_alpha = alpha;
}
void gles_clear(unsigned int mask)
{
    CHECK(mask == GL_COLOR_BUFFER_BIT);
    /* Blur clears its offscreen target before compositing into the display band. */
    if (bound_fbo) return;
    CHECK(scissor_enabled && scissor_count > 0);
    if (scissor_count) clear_scissor = scissors[scissor_count - 1u];
    clear_order = ++command_order;
}

void gles_scissor(int x, int y, int width, int height)
{
    CHECK(scissor_count < sizeof scissors / sizeof scissors[0]);
    scissors[scissor_count++] = (struct FM_Rect){
        x, y, x + width, y + height,
    };
}
void gles_draw_elements(unsigned int mode, int count, unsigned int type,
    const void *indices)
{
    (void)mode; (void)count; (void)type; (void)indices;
    if (!draw_elements_calls) draw_order = ++command_order;
    if (!bound_fbo && !scissor_enabled) ++unscissored_draws;
    if (verify_next_quad) {
        CHECK(color_mask == 15 && blend_equation == 0x8006u && dither_enabled && unpack_alignment == 4);
        CHECK(!texture_enabled[1] && !texcoord_enabled[1]);
        CHECK(!clip_enabled[0] && !clip_enabled[1] && scissor_enabled);
        CHECK(active_unit == 0 && client_unit == 0);
        verify_next_quad = 0;
    }
    if (draw_elements_calls < sizeof drawn_textures / sizeof drawn_textures[0]) {
        drawn_textures[draw_elements_calls] = bound_texture;
        drawn_scales[draw_elements_calls] = texture_scale;
        drawn_targets[draw_elements_calls].framebuffer = bound_fbo;
        drawn_targets[draw_elements_calls].viewport = viewport;
        drawn_targets[draw_elements_calls].projection_left = projection[0];
        drawn_targets[draw_elements_calls].projection_top = projection[3];
        if (scissor_count)
            drawn_targets[draw_elements_calls].scissor = scissors[scissor_count - 1u];
    }
    ++draw_elements_calls;
}

static void quad(int x, int y, int width, int height, int u, int v,
                 int texels_x, int texels_y, unsigned char red,
                 unsigned char alpha, unsigned int texture)
{
    unsigned int i = batch.quads++;
    struct Focal_LayerGLVertex *q = &batch.vertices[i * 4u];
    q[0] = (struct Focal_LayerGLVertex){
        .x = (short)x, .y = (short)y, .u = (short)u, .v = (short)v,
        .rgba = {red, 90, 150, alpha},
    };
    q[1] = q[0]; q[1].x = (short)(x + width); q[1].u = (short)(u + texels_x);
    q[2] = q[1]; q[2].y = (short)(y + height); q[2].v = (short)(v + texels_y);
    q[3] = q[0]; q[3].y = (short)(y + height); q[3].v = (short)(v + texels_y);
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        .first = (unsigned short)i, .count = 1, .texture = (unsigned short)texture,
        .clip = {0, 0, WIDTH, HEIGHT},
    };
}

static void solid(int x, int y, int width, int height, unsigned char red,
                  unsigned char alpha)
{
    quad(x, y, width, height, 1, 1, 0, 0, red, alpha, 0);
}

static void reset(void)
{
    memset(&batch, 0, sizeof batch);
    Focal_LayerGL_initStorage(&batch);
    batch.atlas[FOCAL_LAYER_GL_ATLAS + 1] = 255; /* the solid tile */
    batch.textures[0] = 1;
    batch.textures[1] = 4;
    batch.buffers[0] = 2;
    batch.buffers[1] = 3;
}

static void setup(unsigned int runs)
{
    unsigned int i;
    reset();
    for (i = 0; i < runs; ++i)
        solid(0, 0, WIDTH, HEIGHT, (unsigned char)(40u + i * 40u), 128);
}

static struct FM_GLDamage striped_damage(void)
{
    struct FM_GLDamage damage = {
        .left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT,
        .count = FM_GL_DAMAGE_RECTS,
    };
    unsigned int i;
    for (i = 0; i < damage.count; ++i) {
        damage.rectangles[i] = (struct FM_Rect){
            0, (int)i * 2, WIDTH, (int)(i + 1u) * 2,
        };
    }
    return damage;
}

static void repaint(struct FM_GLDamage *damage)
{
    struct Focal_LayerGLOcclusion occlusion;
    Focal_LayerGLOcclusion_init(&occlusion, &batch, WIDTH, HEIGHT);
    Focal_LayerGLRepaint(&batch, 0, 0, &occlusion, WIDTH, HEIGHT, damage);
}

static void draw(const struct FM_GLDamage *damage)
{
    draw_elements_calls = 0;
    scissor_count = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, damage, 0);
    CHECK(draw_elements_calls == Focal_LayerGLWorkload.draw_calls);
}

static int full_scissor(unsigned int i)
{
    return scissors[i].left == 0 && scissors[i].top == 0 &&
        scissors[i].right == WIDTH && scissors[i].bottom == HEIGHT;
}

#if !FM_GRAPHICS_POOL_UNCACHED /* twelve rows are two uploads there */
UTEST(layer_gl, glyph_spill_page_is_allocated_before_first_upload)
{
    check_result = utest_result;
    const unsigned int spill_page = 1;
    const unsigned int spill_bit = 1u << spill_page;
    memset(&batch, 0, sizeof batch);
    Focal_LayerGL_initStorage(&batch);
    memset(&test_glyphs, 0, sizeof test_glyphs);
    page_allocations = glyph_uploads = next_texture = 0;
    CHECK(Focal_LayerGL_create(&batch) == 0);
    CHECK(page_allocations == 1);
    CHECK(batch.glyph_allocated & spill_bit);

    /* Page one has glyph pixels occupying rows 0 through 12. Its first dirty
     * range starts at row 9, but the first transfer must include all occupied
     * rows because the texture was just allocated. */
    test_glyphs.count = 1;
    test_glyphs.page_state[spill_page] = (struct x70_glyph_page){
        .shelf_y = 9, .shelf_height = 3,
    };
    test_glyphs.dirty = spill_bit;
    test_glyphs.dirty_bounds[spill_page].left = 0;
    test_glyphs.dirty_bounds[spill_page].right = X70_GLYPHS_PAGE;
    test_glyphs.dirty_bounds[spill_page].top = 9;
    test_glyphs.dirty_bounds[spill_page].bottom = 12;
    Focal_LayerGL_prepare(&batch, &test_glyphs);
    CHECK(page_allocations == 1);
    CHECK(glyph_uploads == 1);
    CHECK(batch.glyph_uploaded & spill_bit);
    CHECK(!(test_glyphs.dirty & spill_bit));
    CHECK(uploaded_texture[0] == batch.textures[spill_page + 1]);
    CHECK(uploaded_y[0] == 0 && uploaded_height[0] == 12);

    /* A later insertion dirties only the new rows; the existing page texture
     * is reused while that exact range is transferred. */
    test_glyphs.page_state[spill_page].shelf_height = 6;
    test_glyphs.dirty = spill_bit;
    test_glyphs.dirty_bounds[spill_page].top = 12;
    test_glyphs.dirty_bounds[spill_page].bottom = 15;
    Focal_LayerGL_prepare(&batch, &test_glyphs);
    CHECK(page_allocations == 1);
    CHECK(glyph_uploads == 2);
    CHECK(!(test_glyphs.dirty & spill_bit));
    CHECK(uploaded_texture[1] == batch.textures[spill_page + 1]);
    CHECK(uploaded_y[1] == 12 && uploaded_height[1] == 3);
}
#endif

UTEST(layer_gl, narrow_glyph_upload_preserves_source_rows_and_unpack_alignment)
{
    check_result = utest_result;
    reset();
    memset(&test_glyphs, 0, sizeof test_glyphs);
    for (unsigned int y = 0; y < X70_GLYPHS_PAGE; ++y)
        for (unsigned int x = 0; x < X70_GLYPHS_PAGE; ++x)
            test_glyphs.pages[0][y * X70_GLYPHS_PAGE + x] = (unsigned char)(3u * y + x);
    test_glyphs.count = test_glyphs.dirty = 1;
    test_glyphs.dirty_bounds[0].left = 11;
    test_glyphs.dirty_bounds[0].top = 7;
    test_glyphs.dirty_bounds[0].right = 29;
    test_glyphs.dirty_bounds[0].bottom = 10;
    batch.glyph_allocated = batch.glyph_uploaded = 1;
    glyph_uploads = 0;
    unpack_alignment = 8;
    Focal_LayerGLWorkload = (struct Focal_LayerGLWorkload){0};
    Focal_LayerGL_prepare(&batch, &test_glyphs);
    CHECK(glyph_uploads == 1);
    CHECK(uploaded_x[0] == 8 && uploaded_width[0] == 24);
    CHECK(uploaded_y[0] == 7 && uploaded_height[0] == 3);
    for (unsigned int y = 0; y < 3; ++y)
        for (unsigned int x = 0; x < 24; ++x)
            CHECK(uploaded_pixels[0][y * 24 + x] == (unsigned char)(3u * (y + 7) + x + 8));
    CHECK(unpack_alignment == 8);
    CHECK(Focal_LayerGLWorkload.glyph_bytes == 72);
    CHECK(test_glyphs.dirty == 0);

#if FM_GRAPHICS_POOL_UNCACHED
}

static void pause_upload(void) { ++pauses; }

/* Pages in uncached memory go up in runs of eight rows from the stack, with a pause every 64 rows. */
UTEST(layer_gl, large_glyph_upload_from_uncached_pages_goes_in_parts)
{
    check_result = utest_result;
    reset();
    memset(&test_glyphs, 0, sizeof test_glyphs);
    for (unsigned int i = 0; i < sizeof test_glyphs.pages[0]; ++i)
        test_glyphs.pages[0][i] = (unsigned char)(3u * (i / X70_GLYPHS_PAGE) + i % X70_GLYPHS_PAGE);
    batch.glyph_allocated = batch.glyph_uploaded = 1;
    batch.between_uploads = pause_upload;
    glyph_uploads = pauses = 0;
    memset(received_page, 0, sizeof received_page);
    Focal_LayerGLWorkload = (struct Focal_LayerGLWorkload){0};
    test_glyphs.count = test_glyphs.dirty = 1;
    test_glyphs.dirty_bounds[0].left = 10;
    test_glyphs.dirty_bounds[0].top = 3;
    test_glyphs.dirty_bounds[0].right = 200;
    test_glyphs.dirty_bounds[0].bottom = 200;
    Focal_LayerGL_prepare(&batch, &test_glyphs);
    batch.between_uploads = 0;
    CHECK(glyph_uploads == 25 && pauses == 3);
    CHECK(uploaded_y[0] == 3 && uploaded_height[0] == 8 && uploaded_y[1] == 11);
    CHECK(!memcmp(received_page + 3 * X70_GLYPHS_PAGE, test_glyphs.pages[0] + 3 * X70_GLYPHS_PAGE,
                  197 * X70_GLYPHS_PAGE));
    CHECK(!received_page[3 * X70_GLYPHS_PAGE - 1] && !received_page[200 * X70_GLYPHS_PAGE]);
    CHECK(Focal_LayerGLWorkload.glyph_bytes == 197 * X70_GLYPHS_PAGE);
}
#else
    /* A large rectangle keeps the atlas's stride and uses no packed buffer. */
    test_glyphs.dirty = 1;
    test_glyphs.dirty_bounds[0].left = 10;
    test_glyphs.dirty_bounds[0].top = 0;
    test_glyphs.dirty_bounds[0].right = 200;
    test_glyphs.dirty_bounds[0].bottom = 20;
    Focal_LayerGL_prepare(&batch, &test_glyphs);
    CHECK(glyph_uploads == 2);
    CHECK(uploaded_x[1] == 0 && uploaded_width[1] == X70_GLYPHS_PAGE);
    CHECK(uploaded_y[1] == 0 && uploaded_height[1] == 20);
    CHECK(Focal_LayerGLWorkload.glyph_bytes == 72 + X70_GLYPHS_PAGE * 20);
}
#endif

UTEST(layer_gl, repaint_clears_uncovered_damage_in_one_draw)
{
    check_result = utest_result;
    const unsigned int covered = WIDTH * (HEIGHT - 8u);
    struct FM_GLDamage damage = {.right = WIDTH, .bottom = HEIGHT};
    reset();
    draw_elements_calls = scissor_count = 0;
    solid(0, 0, WIDTH, HEIGHT - 8, 30, 255);
    repaint(&damage);
    CHECK(!damage.opaque);
    CHECK(draw_elements_calls == 2 && full_scissor(0));
    CHECK(Focal_LayerGLWorkload.filled_pixels == WIDTH * HEIGHT);
    CHECK(Focal_LayerGLWorkload.blended_pixels == 0);
    const struct Focal_LayerGLVertex *clear = &batch.vertices[8];
    CHECK(clear[0].x == 0 && clear[0].y == HEIGHT - 8);
    CHECK(clear[2].x == WIDTH && clear[2].y == HEIGHT);

    damage.bottom = HEIGHT - 8;
    draw_elements_calls = scissor_count = 0;
    repaint(&damage);
    CHECK(damage.opaque && draw_elements_calls == 1);
    CHECK(Focal_LayerGLWorkload.filled_pixels == covered);
}

/* The export resolves only painted pixels: the transparent clear around
 * them stays out, overlapping quads merge, quads one call batches stay apart,
 * and an unplanned draw is unknown. */
static unsigned int painted_has(const struct FM_Rect *painted, unsigned int count,
                                int left, int top, int right, int bottom)
{
    unsigned int i, found = 0;
    for (i = 0; i < count; ++i)
        found += painted[i].left == left && painted[i].top == top &&
            painted[i].right == right && painted[i].bottom == bottom;
    return found;
}

UTEST(layer_gl, painted_rectangles_leave_out_the_clear)
{
    check_result = utest_result;
    struct FM_Rect painted[FM_GL_PAINTED_RECTS];
    struct FM_GLDamage damage = {.right = WIDTH, .bottom = HEIGHT};
    unsigned int count;
    reset();
    CHECK(Focal_LayerGL_painted(&batch, 1u, painted) == FM_GL_PAINTED_RECTS + 1u);
    solid(4, 4, 8, 8, 30, 128);
    solid(8, 8, 8, 8, 60, 128);
    solid(40, 2, 6, 4, 90, 128);
    repaint(&damage);
    CHECK(!damage.opaque);
    count = Focal_LayerGL_painted(&batch, 1u, painted);
    CHECK(count == 2u);
    CHECK(painted_has(painted, count, 4, 4, 16, 16) == 1u);
    CHECK(painted_has(painted, count, 40, 2, 46, 6) == 1u);

    /* One call draws both; its bounds would span the screen between them. */
    reset();
    solid(2, 2, 4, 4, 30, 128);
    solid(50, 40, 4, 4, 30, 128);
    damage = (struct FM_GLDamage){.right = WIDTH, .bottom = HEIGHT};
    repaint(&damage);
    CHECK(batch.draw_count == 1u && batch.draws[0].count == 2u);
    count = Focal_LayerGL_painted(&batch, 1u, painted);
    CHECK(count == 2u);
    CHECK(painted_has(painted, count, 2, 2, 6, 6) == 1u);
    CHECK(painted_has(painted, count, 50, 40, 54, 44) == 1u);

    /* Widened to tiles; a full list merges the pair that adds the fewest
     * pixels, here the two quads 2 pixels apart. */
    CHECK(Focal_LayerGL_painted(&batch, 8u, painted) == 2u);
    CHECK(painted_has(painted, 2u, 0, 0, 8, 8) == 1u);
    CHECK(painted_has(painted, 2u, 48, 40, 56, 48) == 1u);
    reset();
    solid(0, 0, 2, 2, 30, 128);
    solid(4, 0, 2, 2, 30, 128);
    for (unsigned int i = 0; i < FM_GL_PAINTED_RECTS - 1u; ++i)
        solid(10 + (int)i * 8, 30, 2, 2, 30, 128);
    damage = (struct FM_GLDamage){.right = WIDTH, .bottom = HEIGHT};
    repaint(&damage);
    count = Focal_LayerGL_painted(&batch, 1u, painted);
    CHECK(count == FM_GL_PAINTED_RECTS);
    CHECK(painted_has(painted, count, 0, 0, 6, 2) == 1u);

    batch.custom_count = 1;
    damage = (struct FM_GLDamage){.right = WIDTH, .bottom = HEIGHT};
    repaint(&damage);
    CHECK(Focal_LayerGL_painted(&batch, 1u, painted) == FM_GL_PAINTED_RECTS + 1u);
}

UTEST(layer_gl, projection_keeps_canvas_at_the_bottom_of_a_padded_viewport)
{
    check_result = utest_result;
    reset();
    solid(0, 0, WIDTH, HEIGHT, 255, 255);
    draw(0);
    CHECK(viewport.left == 0 && viewport.top == 0);
    CHECK(viewport.right == WIDTH && viewport.bottom == HEIGHT);
    CHECK(projection[0] == 0 && projection[1] == WIDTH);
    CHECK(projection[2] == HEIGHT && projection[3] == 0);
    CHECK(full_scissor(0));

    batch.viewport_width = 128;
    batch.viewport_height = 96;
    draw(0);
    CHECK(viewport.left == 0 && viewport.top == 0);
    CHECK(viewport.right == 128 && viewport.bottom == 96);
    CHECK(projection[0] == 0 && projection[1] == 128);
    CHECK(projection[2] == HEIGHT && projection[3] == HEIGHT - 96);
    CHECK(full_scissor(0));
}

UTEST(layer_gl, band_projection_and_scissor_use_the_same_scale)
{
    check_result = utest_result;
    reset();
    solid(0, 0, WIDTH, HEIGHT, 255, 255);
    batch.viewport_width = 128;
    batch.viewport_height = 96;
    batch.view_scale_width = WIDTH;
    batch.view_band_height = 64;

    for (int top = 0; top < HEIGHT; top += HEIGHT / 2) {
        const int bottom = top + HEIGHT / 2;
        const struct FM_GLDamage damage = {.right = WIDTH, .top = top, .bottom = bottom};
        batch.view_band_top = (short)top;
        batch.view_band_bottom = (short)bottom;
        draw(&damage);
        CHECK(viewport.bottom == 96);
        CHECK(projection[1] == WIDTH && projection[2] == bottom);
        CHECK(projection[3] == bottom - 48);
        CHECK(scissor_count == 1);
        CHECK(scissors[0].left == 0 && scissors[0].right == 128);
        CHECK(scissors[0].top == 0 && scissors[0].bottom == 64);
    }
}

UTEST(layer_gl, top_first_view_turns_projection_and_scissor_over)
{
    const struct FM_GLDamage damage = {.left = 8, .right = 40, .top = 4, .bottom = 20};
    check_result = utest_result;
    reset();
    solid(0, 0, WIDTH, HEIGHT, 255, 255);
    draw(&damage);
    CHECK(projection[2] == HEIGHT && projection[3] == 0);
    CHECK(scissor_count == 1);
    CHECK(scissors[0].left == 8 && scissors[0].right == 40);
    CHECK(scissors[0].top == HEIGHT - 20 && scissors[0].bottom == HEIGHT - 4);
    batch.view_top_first = 1;
    draw(&damage);
    CHECK(projection[0] == 0 && projection[1] == WIDTH);
    CHECK(projection[2] == 0 && projection[3] == HEIGHT);
    CHECK(scissor_count == 1);
    CHECK(scissors[0].left == 8 && scissors[0].right == 40);
    CHECK(scissors[0].top == 4 && scissors[0].bottom == 20);
}

UTEST(layer_gl, band_scissor_stops_at_physical_copy_rows)
{
    check_result = utest_result;
    reset();
    solid(0, 0, WIDTH, HEIGHT, 255, 255);
    batch.viewport_width = 128;
    batch.viewport_height = 96;
    batch.view_scale_width = WIDTH;
    batch.view_band_top = 27;
    batch.view_band_bottom = 54;
    batch.view_band_height = 64;
    /* Logical rows 36..45 enclose physical GL rows 24..40 at 64/27. */
    const struct FM_GLDamage damage = {.right = WIDTH, .top = 36, .bottom = 45};
    draw(&damage);
    CHECK(scissor_count == 1);
    CHECK(scissors[0].top < 24 && scissors[0].bottom > 40);

    batch.view_scissor_bottom = 24;
    batch.view_scissor_top = 40;
    draw(&damage);
    CHECK(scissor_count == 1);
    CHECK(scissors[0].left == 0 && scissors[0].right == 128);
    CHECK(scissors[0].top == 24 && scissors[0].bottom == 40);
    CHECK(projection[2] == 54);
}

UTEST(layer_gl, band_clear_runs_after_upload_and_before_drawing)
{
    check_result = utest_result;
    reset();
    batch.viewport_width = 128;
    batch.viewport_height = 96;
    batch.view_scale_width = WIDTH;
    batch.view_band_bottom = HEIGHT / 2;
    batch.view_band_height = 64;
    batch.view_scissor_bottom = 24;
    batch.view_scissor_top = 40;
    struct FM_GLDamage damage = {.right = WIDTH, .bottom = HEIGHT / 2, .opaque = 1};
    solid(0, 0, WIDTH, HEIGHT, 255, 255);

    upload_order = clear_order = draw_order = draw_elements_calls = scissor_count = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 1);
    CHECK(upload_order && upload_order < clear_order && clear_order < draw_order);
    CHECK(clear_alpha == 1.0f);
    CHECK(clear_scissor.left == 0 && clear_scissor.right == 128);
    CHECK(clear_scissor.top == 24 && clear_scissor.bottom == 40);

    /* A band that has become empty must still erase its former pixels. */
    batch.quads = batch.span_count = 0;
    damage.opaque = 0;
    upload_order = clear_order = draw_order = draw_elements_calls = scissor_count = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 1);
    CHECK(clear_order && !upload_order && !draw_order);
    CHECK(clear_alpha == 0.0f);
    CHECK(clear_scissor.left == 0 && clear_scissor.right == 128);
    CHECK(clear_scissor.top == 24 && clear_scissor.bottom == 40);
}

UTEST(layer_gl, fragmented_damage_draw_runs)
{
    check_result = utest_result;
    struct FM_GLDamage damage = striped_damage();
    struct FM_GLDamage box = {.left = 8, .top = 8, .right = 40, .bottom = 24};
    const struct Focal_LayerGLVertex *cut;
    unsigned int i;

    /* Fragmented damage cuts each paint run into its stripes and still draws
     * it with one call, scissored to the damage's bounds. */
    setup(PAINT_RUNS);
    draw(&damage);
    CHECK(Focal_LayerGLWorkload.draw_calls == PAINT_RUNS);
    CHECK(Focal_LayerGLWorkload.blended_pixels == PAINT_RUNS * WIDTH * HEIGHT);
    CHECK(Focal_LayerGLWorkload.filled_pixels == 0);
    CHECK(scissor_count == PAINT_RUNS);
    for (i = 0; i < scissor_count; ++i) CHECK(full_scissor(i));

    /* Paint that does not overlap the calls between joins an earlier call;
     * paint that does keeps its place. */
    reset();
    solid(0, 0, 16, 16, 10, 128);
    solid(20, 0, 16, 16, 20, 128);
    solid(40, 0, 16, 16, 10, 128);
    draw(0);
    CHECK(Focal_LayerGLWorkload.draw_calls == 2);
    reset();
    solid(0, 0, 16, 16, 10, 128);
    solid(8, 0, 16, 16, 20, 128);
    solid(16, 0, 16, 16, 10, 128);
    draw(0);
    CHECK(Focal_LayerGLWorkload.draw_calls == 3);

    /* An opaque cover hides what lies beneath it; opaque solid paint draws
     * unblended. */
    reset();
    solid(0, 0, WIDTH, HEIGHT, 10, 128);
    solid(0, 0, WIDTH, 32, 30, 255);
    draw(0);
    CHECK(Focal_LayerGLWorkload.blended_pixels == WIDTH * (HEIGHT - 32));
    CHECK(Focal_LayerGLWorkload.filled_pixels == WIDTH * 32);

    /* Opaque bands with different paint draw separately, each with its
     * uniform current color: vertex colors draw a level dark. */
    reset();
    solid(0, 0, WIDTH, 8, 10, 255);
    solid(0, 8, WIDTH, 8, 20, 255);
    draw(0);
    CHECK(Focal_LayerGLWorkload.draw_calls == 2);
    CHECK(batch.draws[0].solid && batch.draws[0].uniform);
    CHECK(batch.draws[1].solid && batch.draws[1].uniform);

    /* A glyph-like quad, one texel per pixel and mirrored horizontally, is
     * cut to the damage with the texels the scissor would have kept. */
    reset();
    quad(30, 4, -20, 24, 100, 50, 20, 24, 255, 255, 1);
    draw(&box);
    CHECK(Focal_LayerGLWorkload.draw_calls == 1);
    CHECK(Focal_LayerGLWorkload.blended_pixels == 20 * 16);
    cut = &batch.vertices[4];
    CHECK(cut[0].x == 30 && cut[1].x == 10 && cut[0].y == 8 && cut[2].y == 24);
    CHECK(cut[0].u == 100 && cut[1].u == 120 && cut[0].v == 54 && cut[2].v == 70);
    /* The submitted copy follows the cut part. */
    CHECK(batch.draws[0].offset == 2);
    CHECK(!memcmp(&batch.vertices[8], cut, 4 * sizeof *cut));

    /* Cutting the mirrored axis reverses the screen offset in atlas space. */
    reset();
    quad(30, 4, -20, 24, 100, 50, 20, 24, 255, 255, 1);
    const struct FM_GLDamage inset = {.left = 15, .top = 8, .right = 25, .bottom = 24};
    draw(&inset);
    CHECK(batch.draws[0].offset == 2);
    CHECK(cut[0].x == 25 && cut[1].x == 15);
    CHECK(cut[0].u == 105 && cut[1].u == 115);

    /* A shaded quad keeps its original colors under a partial scissor. */
    reset();
    solid(0, 0, 48, 32, 255, 128);
    batch.vertices[2].rgba[3] = batch.vertices[3].rgba[3] = 64;
    batch.shaded_spans[0] = 1u;
    draw(&box);
    CHECK(batch.draws[0].offset == 1 && !batch.draws[0].uniform);
    CHECK(!memcmp(&batch.vertices[4], &batch.vertices[0], 4 * sizeof *cut));
    CHECK(scissors[0].left == 8 && scissors[0].right == 40);

    /* A scaled quad cannot be cut: it draws whole under the damage. */
    reset();
    quad(0, 0, 48, 32, 0, 0, 24, 16, 255, 255, 1);
    draw(&box);
    CHECK(Focal_LayerGLWorkload.draw_calls == 1);
    CHECK(batch.draws[0].offset == 1);
    CHECK(!memcmp(&batch.vertices[4], &batch.vertices[0], 4 * sizeof *cut));
    CHECK(scissors[0].left == 8 && scissors[0].top == HEIGHT - 24);
    CHECK(scissors[0].right == 40 && scissors[0].bottom == HEIGHT - 8);
    /* Independent icon and artwork caches keep their own texture dimensions. */
    reset();
    quad(0, 0, 48, 32, 1, 1, 24, 16, 255, 255, FOCAL_LAYER_GL_VECTOR_TEXTURE);
    quad(0, 0, 48, 32, 1, 1, 24, 16, 255, 255,
         FOCAL_LAYER_GL_VECTOR_TEXTURE + X70_VECTORS_PAGES);
    quad(0, 0, 48, 32, 1, 1, 24, 16, 255, 255, FOCAL_LAYER_GL_VECTOR_TEXTURE);
    struct x70_vectors icons = {.page_size = 128, .textures = {501}};
    struct x70_vectors artwork = {.page_size = 512, .textures = {502}};
    const struct x70_vector_atlases atlases = {{&icons, &artwork}};
    draw_elements_calls = scissor_count = 0;
    Focal_LayerGLDraw(&batch, 0, &atlases, WIDTH, HEIGHT, 0, 0);
    CHECK(draw_elements_calls == 3);
    CHECK(drawn_textures[0] == 501 && drawn_textures[1] == 502 && drawn_textures[2] == 501);
    CHECK(drawn_scales[0] == 1.0f / 128 && drawn_scales[1] == 1.0f / 512 &&
           drawn_scales[2] == 1.0f / 128);
}

static int custom_creates, custom_draws, custom_destroys, custom_at_draw, custom_errors;
static struct Focal_LayerGLCustomFrame custom_frame;
static int custom_create(void *context)
{
    (void)context; ++custom_creates;
    if (verify_custom_state) gles_disable(GL_SCISSOR_TEST);
    return 0;
}
static int custom_draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    ++custom_draws;
    custom_at_draw = (int)draw_elements_calls;
    custom_frame = *frame;
    if (verify_custom_state) {
        if (!scissor_enabled || !scissor_count ||
            scissors[scissor_count - 1].left != frame->scissor[0] ||
            scissors[scissor_count - 1].top != HEIGHT - frame->scissor[3]) {
            *check_result = 1;
            return -1;
        }
        gles_color_mask(0, 0, 0, 0);
        gles_pixel_store(GL_UNPACK_ALIGNMENT, 8);
        gles_blend_equation(0x800au);
        gles_disable(0x0bd0u);
        gles_disable(GL_SCISSOR_TEST);
        gles_active_texture(GL_TEXTURE1);
        gles_enable(GL_TEXTURE_2D);
        gles_client_active_texture(GL_TEXTURE1);
        gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
        gles_enable(0x3000u);
        gles_enable(0x3001u);
        verify_next_quad = 1;
    }
    return 0;
}
static void custom_destroy(void *context, const void *owner) { (void)context; (void)owner; ++custom_destroys; }

UTEST(layer_gl, custom_is_a_barrier_and_has_a_lifetime)
{
    check_result = utest_result;
    struct Focal_LayerGLCustom custom = {.create = custom_create, .draw = custom_draw, .destroy = custom_destroy};
    int id = Focal_LayerGL_registerCustom(&custom);
    CHECK(id > 0);
    Focal_LayerGL_customEnable(id, 1);
    reset();
    custom_creates = custom_draws = custom_destroys = 0;
    solid(0, 0, 16, 16, 10, 128);
    batch.custom_count = 1;
    batch.custom[0].id = (unsigned int)id;
    const struct Focal_LayerGLCustomValues values = {0x12345678u, 0xabcdefu};
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .box = {4, 4, 40, 40}, .scissor = {2, 3, 50, 51},
        .opacity = 0.5f, .payload = &values, .payload_size = sizeof values,
    };
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = 0,
    };
    solid(40, 0, 16, 16, 10, 128);
    verify_custom_state = 1;
    draw(0);
    CHECK(!verify_next_quad);
    verify_custom_state = 0;
    CHECK(custom_creates == 1 && custom_draws == 1 && custom_at_draw == 1);
    CHECK(draw_elements_calls == 2);
    CHECK(custom_frame.box[0] == 4 && custom_frame.box[2] == 40);
    CHECK(custom_frame.scissor[0] == 2 && custom_frame.scissor[3] == 51);
    CHECK(custom_frame.opacity == 0.5f && Focal_LayerGL_readValues(&custom_frame).value == 0x12345678u);
    CHECK(Focal_LayerGL_readValues(&custom_frame).param == 0xabcdefu && custom_frame.width == WIDTH && custom_frame.height == HEIGHT);
    draw(0);
    CHECK(custom_creates == 1 && custom_draws == 2);
    solid(0, 0, WIDTH, HEIGHT, 50, 255);
    draw(0);
    CHECK(custom_draws == 3);
    batch.custom_count = batch.span_count = 0;
    struct FM_GLDamage no_damage = {0};
    draw(&no_damage);
    CHECK(custom_destroys == 1);
    Focal_LayerGL_customEnable(id, 0);
}

static int failing_draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    if (Focal_LayerGL_pushTarget(frame->batch, 101, &(struct FM_Rect){0, 0, 8, 8}))
        *check_result = 1;
    return -1;
}

UTEST(layer_gl, custom_draw_failure_aborts_frame_and_unwinds_target)
{
    check_result = utest_result;
    const int id = Focal_LayerGL_registerCustom(&(struct Focal_LayerGLCustom){.draw = failing_draw});
    CHECK(id > 0);
    Focal_LayerGL_customEnable(id, 1);
    reset();
    batch.custom_count = 1;
    batch.custom[0] = (struct Focal_LayerGLCommand){
        .id = (unsigned int)id, .frame = {.scissor = {0, 0, WIDTH, HEIGHT}},
    };
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE};
    solid(0, 0, WIDTH, HEIGHT, 10, 255);
    draw_elements_calls = 0;
    CHECK(Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, 0, 0) < 0);
    CHECK(!draw_elements_calls && !bound_fbo && !batch.target);
    Focal_LayerGL_customEnable(id, 0);
}

static int failing_create(void *context) { (void)context; ++custom_creates; return -1; }

UTEST(layer_gl, custom_survives_cover_and_reports_failed_create_once)
{
    check_result = utest_result;
    struct Focal_LayerGLCustom custom = {.create = failing_create, .draw = custom_draw, .destroy = custom_destroy};
    int id = Focal_LayerGL_registerCustom(&custom);
    Focal_LayerGL_customEnable(id, 1);
    reset();
    custom_creates = custom_draws = custom_destroys = custom_errors = 0;
    batch.custom_count = 1;
    batch.custom[0].id = (unsigned int)id;
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .box = {0, 0, WIDTH, HEIGHT}, .scissor = {0, 0, WIDTH, HEIGHT}, .opacity = 1,
    };
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE,
    };
    solid(0, 0, WIDTH, HEIGHT, 10, 255);
    draw(0);
    draw(0);
    CHECK(custom_creates == 1 && custom_errors == 1 && custom_draws == 0);
    batch.span_count = batch.custom_count = 0;
    draw(0);
    CHECK(custom_destroys == 0);
    Focal_LayerGL_customEnable(id, 0);
}

static unsigned int custom_change_count;
static void custom_changed(void) { ++custom_change_count; }

UTEST(layer_gl, registering_an_enabled_custom_marks_nothing_stale)
{
    /* X-E2S 1.11 camera (boot-first-frame run 07c, 5 boots): a drawer registered
     * while Focal's first frame was laid out notified a change, the runtime
     * redrew, and the first show waited out its 500 ms bound for a frame
     * already drawn. A new id is in no drawn batch: registering it enabled
     * changes nothing on screen. Later changes still notify. */
    const struct Focal_LayerGLCustom custom = {.draw = custom_draw};
    custom_change_count = 0;
    Focal_LayerGL_setCustomChanged(custom_changed);
    int id = Focal_LayerGL_registerEnabledCustom(&custom);
    ASSERT_GT(id, 0);
    ASSERT_TRUE(Focal_LayerGL_customEnabled((unsigned int)id - 1u));
    Focal_LayerGL_customEnable(id, 1);
    ASSERT_EQ(custom_change_count, 0u);
    Focal_LayerGL_customEnable(id, 0);
    ASSERT_EQ(custom_change_count, 1u);
    Focal_LayerGL_setCustomChanged(0);
}

UTEST(layer_gl, custom_enable_controls_drawing_and_lifetime)
{
    check_result = utest_result;
    const struct Focal_LayerGLCustom custom = {
        .create = custom_create, .draw = custom_draw, .destroy = custom_destroy,
    };
    int id = Focal_LayerGL_registerCustom(&custom);
    CHECK(id > 0);
    custom_change_count = 0;
    Focal_LayerGL_setCustomChanged(custom_changed);
    Focal_LayerGL_customEnable(id, 1);
    Focal_LayerGL_customEnable(id, 0);
    Focal_LayerGL_customEnable(0, 1);
    Focal_LayerGL_customEnable(-1, 1);
    Focal_LayerGL_customEnable(id, 0);
    CHECK(custom_change_count == 2);
    reset();
    custom_creates = custom_draws = custom_destroys = 0;
    batch.custom_count = 1;
    batch.custom[0].id = (unsigned int)id;
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .box = {0, 0, WIDTH, HEIGHT}, .scissor = {0, 0, WIDTH, HEIGHT}, .opacity = 1,
    };
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE,
    };
    draw(0);
    CHECK(custom_creates == 0 && custom_draws == 0 && custom_destroys == 0);
    Focal_LayerGL_customEnable(id, 1);
    draw(0);
    CHECK(custom_creates == 1 && custom_draws == 1);
    Focal_LayerGL_customEnable(id, 0);
    draw(0);
    CHECK(custom_draws == 1 && custom_destroys == 1);
    Focal_LayerGL_customEnable(id, 1);
    draw(0);
    CHECK(custom_creates == 2 && custom_draws == 2);
    Focal_LayerGL_destroy(&batch);
    CHECK(custom_destroys == 2);
    Focal_LayerGL_customEnable(id, 0);
    Focal_LayerGL_setCustomChanged(0);
}

UTEST(draw_damage, context_recreation_keeps_the_built_batch)
{
    check_result = utest_result;
    reset();
    track_quad_buffers = 1;
    CHECK(Focal_LayerGL_create(&batch) == 0);
    CHECK(quad_vertex_bytes == FOCAL_LAYER_GL_QUADS * 4u * sizeof batch.vertices[0]);
    CHECK(quad_index_bytes == FOCAL_LAYER_GL_QUADS * 6u * sizeof(unsigned short));
    CHECK(largest_quad_index == FOCAL_LAYER_GL_QUADS * 4u - 1u);
    solid(0, 0, WIDTH, HEIGHT, 80, 128);
    Focal_LayerGL_destroy(&batch);
    CHECK(Focal_LayerGL_create(&batch) == 0);
    CHECK(batch.vertices[0].rgba[0] == 80);
    Focal_LayerGL_destroy(&batch);
    track_quad_buffers = 0;
}

#ifdef FOCAL_TEST_DRAW_IMAGE
static int split_image(const void *state, const struct Focal_LayerGLVertex corners[4],
                       const short clip[4], int across, Focal_LayerGLQuadSink emit, void *context)
{
    (void)state; (void)clip; (void)across;
    if (corners[0].y != 6 || corners[2].y != 58) return -1;
    struct Focal_LayerGLVertex piece[4];
    memcpy(piece, corners, sizeof piece);
    piece[1].x = piece[2].x = 32;
    piece[1].u = piece[2].u = 2;
    if (emit(context, piece)) return -1;
    memcpy(piece, corners, sizeof piece);
    piece[0].x = piece[3].x = 32;
    piece[0].u = piece[3].u = 2;
    return emit(context, piece);
}

UTEST(layer_gl, fitted_image_keeps_the_geometry_of_each_split_piece)
{
    check_result = utest_result;
    reset();
    Focal_LayerGL_setCustomMemory(allocate_block, free_block);
    static const uint32_t pixels[5 * 4] = {0xffffffffu};
    static const struct Focal_LayerGLFilter filter = {.split_quad = split_image};
    const int drawer = Focal_LayerGL_imageDrawer();
    ASSERT_GT(drawer, 0);
    ASSERT_EQ(0, Focal_LayerGL_setImage(0, &(struct Focal_LayerGLImage){
        .pixels = pixels, .width = 5, .height = 4, .pitch = 5, .revision = 1, .fit_pixels = 1,
    }));
    const struct Focal_LayerGLCustomValues values = {.param = 1};
    batch.viewport_width = batch.viewport_height = batch.view_band_height = batch.view_output_height = 96;
    batch.view_scale_width = batch.view_band_bottom = 64;
    batch.custom_count = batch.span_count = 1;
    batch.spans[0].texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE;
    batch.custom[0] = (struct Focal_LayerGLCommand){
        .id = (unsigned int)drawer, .frame = {
            .box = {0, 0, 64, 64}, .scissor = {0, 0, 64, 64}, .opacity = 1,
            .split_filter = &filter, .payload = &values, .payload_size = sizeof values,
        },
    };

    image_piece_count = 0;
    ASSERT_EQ(0, Focal_LayerGLDraw(&batch, 0, 0, 64, 64, 0, 0));
    ASSERT_EQ(2u, image_piece_count);
    EXPECT_EQ(0.0f, image_pieces[0][0]);
    EXPECT_EQ(image_pieces[0][2], image_pieces[1][0]);
    EXPECT_TRUE(image_pieces[0][2] > 31.6f && image_pieces[0][2] < 31.7f);
    EXPECT_TRUE(image_pieces[1][2] > 63.3f && image_pieces[1][2] < 63.4f);
    EXPECT_TRUE(image_pieces[0][1] > 6.6f && image_pieces[0][1] < 6.7f);
    EXPECT_TRUE(image_pieces[1][5] > 57.3f && image_pieces[1][5] < 57.4f);
    Focal_LayerGL_releaseCustom(&batch);
}

static unsigned int draw_image_gl_order;
static const struct Focal_LayerGLImageLease *draw_image_lease;

static unsigned int draw_image_revision(unsigned int revision, const uint32_t *pixels)
{
    const int drawer = Focal_LayerGL_imageDrawer();
    Focal_LayerGL_setImage(1, &(struct Focal_LayerGLImage){
        .pixels = pixels, .width = 4, .height = 3, .pitch = 4, .revision = revision,
        .gl_order = draw_image_gl_order,
        .lease = draw_image_lease,
    });
    const struct Focal_LayerGLCustomValues values = {.value = 1, .param = revision};
    batch.viewport_width = batch.viewport_height = batch.view_band_height = batch.view_output_height = 64;
    batch.view_scale_width = batch.view_band_bottom = 64;
    batch.custom_count = batch.span_count = 1;
    batch.spans[0].texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE;
    batch.custom[0] = (struct Focal_LayerGLCommand){
        .id = (unsigned int)drawer, .frame = {
            .box = {0, 0, 32, 24}, .scissor = {0, 0, 64, 64}, .opacity = 1,
            .payload = &values, .payload_size = sizeof values,
        },
    };
    glyph_uploads = 0;
    Focal_LayerGLDraw(&batch, 0, 0, 64, 64, 0, 0);
    return glyph_uploads;
}

UTEST(layer_gl, image_uploads_whole_in_one_call)
{
    check_result = utest_result;
    reset();
    Focal_LayerGL_setCustomMemory(allocate_block, free_block);
    static const uint32_t first[4 * 3] = {0x11223344u}, second[4 * 3] = {0x55667788u};
    ASSERT_EQ(1u, draw_image_revision(1, first));
    EXPECT_EQ(0u, uploaded_y[0]);
    EXPECT_EQ(3u, uploaded_height[0]);
    EXPECT_EQ(4u, uploaded_width[0]);
    EXPECT_EQ(1u, draw_image_revision(2, second));
    EXPECT_EQ(3u, uploaded_height[0]);
    EXPECT_EQ(0u, draw_image_revision(2, second));
    /* The texture has the pixels: no copy stays while it exists. */
    EXPECT_EQ(0u, allocations);
    Focal_LayerGL_releaseCustom(&batch);
    EXPECT_EQ(0u, allocations);
}

UTEST(layer_gl, image_uploads_in_bands_when_the_heap_is_short)
{
    check_result = utest_result;
    reset();
    static const uint32_t pixels[4 * 3] = {0x11223344u};
    allocation_limit = 4 * 4; /* one row */
    EXPECT_EQ(3u, draw_image_revision(1, pixels));
    for (unsigned int row = 0; row < 3; ++row) {
        EXPECT_EQ(row, uploaded_y[row]);
        EXPECT_EQ(1u, uploaded_height[row]);
    }
    EXPECT_EQ(0u, draw_image_revision(1, pixels));
    EXPECT_EQ(0u, allocations);
    allocation_limit = 0;
    Focal_LayerGL_releaseCustom(&batch);
    EXPECT_EQ(0u, allocations);
}

UTEST(layer_gl, image_in_gl_order_needs_no_heap)
{
    check_result = utest_result;
    reset();
    static const uint32_t pixels[4 * 3] = {0x11223344u};
    allocation_limit = 1;
    draw_image_gl_order = 1;
    EXPECT_EQ(1u, draw_image_revision(1, pixels));
    EXPECT_EQ(3u, uploaded_height[0]);
    draw_image_gl_order = allocation_limit = 0;
    EXPECT_EQ(0u, allocations);
    Focal_LayerGL_releaseCustom(&batch);
}

static int refuse_lease(const struct Focal_LayerGLImage *image) { (void)image; return 0; }
static void release_nothing(void) {}

UTEST(layer_gl, image_whose_source_is_gone_keeps_no_copy)
{
    check_result = utest_result;
    reset();
    static const uint32_t pixels[4 * 3] = {0x11223344u};
    static const struct Focal_LayerGLImageLease lease = {refuse_lease, release_nothing};
    draw_image_lease = &lease;
    EXPECT_EQ(0u, draw_image_revision(1, pixels));
    draw_image_lease = 0;
    EXPECT_EQ(0u, allocations);
    Focal_LayerGL_releaseCustom(&batch);
}

UTEST(layer_gl, image_keeps_its_drawn_picture_while_the_next_is_published)
{
    check_result = utest_result;
    reset();
    Focal_LayerGL_setCustomMemory(allocate_block, free_block);
    static const uint32_t pixels[2][5 * 4] = {{0xffffffffu}, {0xffu}};
    static const struct Focal_LayerGLFilter filter = {.split_quad = split_image};
    const int drawer = Focal_LayerGL_imageDrawer();
    ASSERT_GT(drawer, 0);
    struct Focal_LayerGLImage image = {
        .pixels = pixels[0], .width = 5, .height = 4, .pitch = 5, .revision = 7,
        .fit_pixels = 1,
    };
    struct Focal_LayerGLCustomValues values = {.param = 7};
    ASSERT_EQ(0, Focal_LayerGL_setImage(0, &image));
    batch.viewport_width = batch.viewport_height = batch.view_band_height = batch.view_output_height = 96;
    batch.view_scale_width = batch.view_band_bottom = 64;
    batch.custom_count = batch.span_count = 1;
    batch.spans[0].texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE;
    batch.custom[0] = (struct Focal_LayerGLCommand){
        .id = (unsigned int)drawer, .frame = {
            .box = {0, 0, 64, 64}, .scissor = {0, 0, 64, 64}, .opacity = 1,
            .split_filter = &filter, .payload = &values, .payload_size = sizeof values,
        },
    };
    image_piece_count = 0;
    ASSERT_EQ(0, Focal_LayerGLDraw(&batch, 0, 0, 64, 64, 0, 0));
    ASSERT_EQ(2u, image_piece_count);

    /* The layout of the next frame publishes its picture before this frame,
     * which still names the last one, is drawn. */
    image.pixels = pixels[1];
    image.revision = 8;
    ASSERT_EQ(0, Focal_LayerGL_setImage(0, &image));
    image_piece_count = 0;
    ASSERT_EQ(0, Focal_LayerGLDraw(&batch, 0, 0, 64, 64, 0, 0));
    EXPECT_EQ(2u, image_piece_count);

    /* A frame whose own picture was never uploaded draws the newest one, so
     * the slot does not blink for that frame. */
    values.param = 9;
    image_piece_count = 0;
    glyph_uploads = 0;
    ASSERT_EQ(0, Focal_LayerGLDraw(&batch, 0, 0, 64, 64, 0, 0));
    EXPECT_EQ(2u, image_piece_count);
    EXPECT_EQ(1u, glyph_uploads);
    Focal_LayerGL_releaseCustom(&batch);
}
#endif

UTEST(layer_gl, frame_past_the_draw_limit_keeps_occlusion)
{
    check_result = utest_result;
    enum { LAYERS = FOCAL_LAYER_GL_DRAWS + 6 };
    const unsigned int half = WIDTH * (HEIGHT / 2);
    unsigned int i;

    /* Each translucent layer overlaps the last, so each needs its own call:
     * more calls than one plan holds. The opaque cover over the top half
     * still hides that half of every layer beneath it. */
    reset();
    solid(0, 0, WIDTH, HEIGHT, 200, 128);
    for (i = 0; i < LAYERS; ++i) solid(0, 0, WIDTH, HEIGHT, (unsigned char)i, 128);
    solid(0, 0, WIDTH, HEIGHT / 2, 250, 255);
    draw(0);
    CHECK(Focal_LayerGLWorkload.draw_calls == LAYERS + 2u);
    CHECK(Focal_LayerGLWorkload.blended_pixels == (LAYERS + 1u) * half);
    CHECK(Focal_LayerGLWorkload.filled_pixels == half);
    /* Calls run in batch order: the cover draws last. */
    CHECK(batch.draw_count && batch.draws[batch.draw_count - 1u].solid);
    /* Only the last chunk's calls remain, so the painted area is unknown. */
    struct FM_Rect painted[FM_GL_PAINTED_RECTS];
    CHECK(Focal_LayerGL_painted(&batch, 1, painted) == FM_GL_PAINTED_RECTS + 1u);
}

UTEST_MAIN()

void FM_Log_text(const char *text, unsigned int value) { (void)text; (void)value; ++custom_errors; }
