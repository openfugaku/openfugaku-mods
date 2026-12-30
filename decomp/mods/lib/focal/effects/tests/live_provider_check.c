/* Exercise the provider through the real renderer with the existing GL recorder. */
struct Focal_LayerGL;
static int test_create_with_allocator(struct Focal_LayerGL *value);
#define gles_check_framebuffer_status recorded_framebuffer_status
#define gles_gen_textures recorded_gen_textures
#define gles_tex_image2d recorded_tex_image2d
#define gles_tex_sub_image2d recorded_tex_sub_image2d
#define Focal_LayerGL_create test_create_with_allocator
#include "draw_check.c"
#undef Focal_LayerGL_create
int Focal_LayerGL_create(struct Focal_LayerGL *value);
#undef gles_check_framebuffer_status
#undef gles_gen_textures
#undef gles_tex_image2d
#undef gles_tex_sub_image2d
#include "focal_live_backdrop.h"

static int allocation_failure, allocations_before_failure, texture_failure, sample_texture_failure;
static int framebuffer_failure, live_blocks, allocations;
static void *live_allocate(unsigned int bytes)
{
    if (allocation_failure && !allocations_before_failure--) return 0;
    void *block = malloc(bytes);
    if (block) { ++live_blocks; ++allocations; }
    return block;
}
static void live_free(void *block) { if (block) --live_blocks; free(block); }
void gles_gen_textures(int count, unsigned int *textures)
{
    if (texture_failure && --texture_failure == 0) {
        memset(textures, 0, (size_t)count * sizeof *textures);
        return;
    }
    recorded_gen_textures(count, textures);
}
unsigned int gles_check_framebuffer_status(unsigned int target)
{
    return framebuffer_failure ? 0 : recorded_framebuffer_status(target);
}
static int test_create_with_allocator(struct Focal_LayerGL *value)
{
    if (!value->allocate) Focal_LayerGL_setAllocator(value, live_allocate, live_free);
    return Focal_LayerGL_create(value);
}
static int sample_calls, sample_result;
static unsigned int picture_revision;
static int change_during_sample;
unsigned int Focal_FluidLive_revision(void) { return picture_revision; }
static int sample_x, sample_y, sample_w, sample_h;
static int sample_vw, sample_vh, sample_ow, sample_oh;
static int camera_storage, camera_uploads;
void gles_tex_image2d(unsigned int target, int level, int internal_format,
    int w, int h, int border, unsigned int format, unsigned int type, const void *pixels)
{
    if (type == GL_UNSIGNED_SHORT_5_6_5) ++camera_storage;
    recorded_tex_image2d(target,level,internal_format,w,h,border,format,type,pixels);
}
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y,
    int w, int h, unsigned int format, unsigned int type, const void *pixels)
{
    if (type == GL_UNSIGNED_SHORT_5_6_5) ++camera_uploads;
    recorded_tex_sub_image2d(target,level,x,y,w,h,format,type,pixels);
}
int Focal_FluidLive_sample(int x, int y, int w, int h, int vw, int vh,
                          unsigned short *dest, int ow, int oh)
{
    ++sample_calls;
    texture_failure = sample_texture_failure;
    if (change_during_sample) ++picture_revision;
    sample_ow = ow; sample_oh = oh;
    sample_x = x; sample_y = y; sample_w = w; sample_h = h;
    sample_vw = vw; sample_vh = vh;
    for (int i = 0; i < ow * oh; ++i) dest[i] = 0xf800;
    return sample_result;
}

UTEST(layer_gl, live_provider_root_zero_blur_and_declined_sample)
{
    check_result = utest_result;
    reset();
    CHECK(Focal_LayerGL_create(&batch) == 0);
    Focal_LayerGL_setAllocator(&batch, live_allocate, live_free);
    batch.custom_count = batch.span_count = 1;
    CHECK(Focal_Effects_register() == 0);
    const struct Focal_EffectsBackdrop material = {.param = 8u << 16};
    batch.custom[0].id = (uint32_t)Focal_Effects_drawers.backdrop;
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .box = {8, 8, 56, 56}, .scissor = {0, 0, WIDTH, HEIGHT},
        .x = 8, .y = 8, .scale_x = 1, .scale_y = 1, .local_width = 48, .local_height = 48,
        .opacity = 1, .payload = &material, .payload_size = sizeof material,
    };
    batch.spans[0] = (struct Focal_LayerGLSpan){
        .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = 0};
    const struct FM_GLDamage damage = {.left=0,.top=0,.right=WIDTH,.bottom=HEIGHT};
    sample_calls = 0;
    sample_result = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    CHECK(sample_calls == 1);
    unsigned int baseline = draw_elements_calls;
    sample_result = 1;
    picture_revision = 1;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    CHECK(sample_calls == 2);
    CHECK(sample_x >= 0 && sample_y >= 0);
    CHECK(sample_x + sample_w <= WIDTH && sample_y + sample_h <= HEIGHT);
    CHECK(sample_vw == WIDTH && sample_vh == HEIGHT);
    CHECK(draw_elements_calls > baseline + 2);
    const int storage = camera_storage, uploads = camera_uploads;
    const unsigned int draws = draw_elements_calls;
    const int textures = live_textures, cpu_allocations = allocations;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    CHECK(camera_storage == storage && camera_uploads == uploads);
    CHECK(sample_calls == 2);
    CHECK(live_textures == textures && allocations == cpu_allocations);
    CHECK(draw_elements_calls - draws < 16);
    ++picture_revision;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    CHECK(camera_uploads == uploads + 1 && sample_calls == 3);
    CHECK(camera_storage == storage && allocations == cpu_allocations);
    change_during_sample = 1; ++picture_revision;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    change_during_sample = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    CHECK(camera_uploads == uploads + 3 && sample_calls == 5);
    picture_revision = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &damage, 0);
    CHECK(camera_uploads == uploads + 5 && sample_calls == 7);
    sample_result = 0;
    Focal_LayerGL_destroy(&batch);
}

UTEST(layer_gl, live_band_uses_logical_rows_with_backing_offset)
{
    check_result = utest_result;
    allow_anisotropic_scale = 1;
    reset();
    Focal_LayerGL_setAllocator(&batch, live_allocate, live_free);
    CHECK(Focal_LayerGL_create(&batch) == 0);
    batch.viewport_width = 128; batch.viewport_height = 192;
    batch.view_scale_width = WIDTH;
    batch.view_band_top = 16; batch.view_band_bottom = 48;
    batch.view_band_height = 64; batch.viewport_y = 80;
    batch.custom_count = batch.span_count = 1;
    CHECK(Focal_Effects_register() == 0);
    struct Focal_EffectsBackdrop material = {.refraction = 4, .param = 16u << 16};
    batch.custom[0].id = (uint32_t)Focal_Effects_drawers.backdrop;
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .box = {8, 24, 56, 40}, .scissor = {0, 16, 64, 48},
        .x = 8, .y = 24, .scale_x = 1, .scale_y = 1, .local_width = 48, .local_height = 16,
        .opacity = 1, .payload = &material, .payload_size = sizeof material,
    };
    batch.spans[0] = (struct Focal_LayerGLSpan){.texture=FOCAL_LAYER_GL_CUSTOM_TEXTURE};
    const struct FM_GLDamage damage = {.left=0,.top=16,.right=64,.bottom=48};
    sample_result = 1; sample_calls = 0; picture_revision = 9;
    Focal_LayerGLDraw(&batch,0,0,WIDTH,HEIGHT,&damage, 0);
    CHECK(sample_calls == 1);
    CHECK(sample_x == 4 && sample_y == 20 && sample_w == 56 && sample_h == 24);
    CHECK(sample_vw == WIDTH && sample_vh == HEIGHT);
    CHECK(sample_ow == 112 && sample_oh == 48);
    /* Moving only the backing allocation leaves the source crop unchanged. */
    batch.viewport_y = 0;
    Focal_LayerGLDraw(&batch,0,0,WIDTH,HEIGHT,&damage, 0);
    CHECK(sample_calls == 1);
    material.param |= 50;
    Focal_LayerGLDraw(&batch,0,0,WIDTH,HEIGHT,&damage, 0);
    CHECK(sample_ow == 64 && sample_oh == 27 && sample_calls == 2);
    Focal_LayerGL_destroy(&batch);
    sample_result = 0; picture_revision = 0;
    allow_anisotropic_scale = 0;
}

UTEST(layer_gl, live_resource_failure_restores_root_and_draws_ui)
{
    check_result = utest_result;
    for (int failure = 0; failure < 4; ++failure) {
        const int initial_textures = live_textures, initial_fbos = live_fbos;
        reset();
        Focal_LayerGL_setAllocator(&batch, live_allocate, live_free);
        CHECK(Focal_LayerGL_create(&batch) == 0);
        batch.custom_count = batch.span_count = 1;
        CHECK(Focal_Effects_register() == 0);
        const struct Focal_EffectsBackdrop material = {.param = 16u << 16};
        batch.custom[0].id = (uint32_t)Focal_Effects_drawers.backdrop;
        batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
            .box = {8, 8, 56, 56}, .scissor = {0, 0, 64, 64},
            .x = 8, .y = 8, .scale_x = 1, .scale_y = 1, .local_width = 48, .local_height = 48,
            .opacity = 1, .payload = &material, .payload_size = sizeof material,
        };
        batch.spans[0] = (struct Focal_LayerGLSpan){.texture=FOCAL_LAYER_GL_CUSTOM_TEXTURE};
        const struct FM_GLDamage damage = {.left=0,.top=0,.right=64,.bottom=64};
        sample_result = 1;
        allocation_failure = failure == 0;
        allocations_before_failure = 1; /* Allow the effect slot before failing live pixels. */
        framebuffer_failure = failure == 1;
        sample_texture_failure = failure >= 2 ? failure - 1 : 0;
        unsigned int before = draw_elements_calls;
        const int samples_before = sample_calls;
        Focal_LayerGLDraw(&batch,0,0,WIDTH,HEIGHT,&damage, 0);
        EXPECT_EQ(samples_before + (failure != 0), sample_calls);
        CHECK(draw_elements_calls > before);
        CHECK(bound_fbo == 0 && unpack_alignment == 4);
        CHECK(!texture_enabled[1] && !texcoord_enabled[1]);
        /* An aligned rectangular pane needs no coverage texture. */
        EXPECT_EQ(1, live_blocks);
        EXPECT_EQ(initial_fbos, live_fbos);
        allocation_failure = texture_failure = framebuffer_failure = sample_texture_failure = 0;
        Focal_LayerGL_destroy(&batch);
        CHECK(live_blocks == 0 && live_textures == initial_textures && live_fbos == initial_fbos);
        sample_result = 0;
    }
}
