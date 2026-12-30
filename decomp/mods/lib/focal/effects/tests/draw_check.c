#include "../../gl-renderer/tests/draw_damage_check.c"
#include "focal_effects_payloads.h"

static unsigned int effect_test_allocations;
static void *effect_test_allocate(unsigned int size)
{
    ++effect_test_allocations;
    return malloc(size);
}

UTEST(layer_gl, animated_mesh_reuses_cpu_and_gl_storage)
{
    check_result = utest_result;
    reset();
    Focal_LayerGL_setAllocator(&batch, effect_test_allocate, free);
    ASSERT_EQ(0, Focal_LayerGL_create(&batch));
    ASSERT_EQ(0, Focal_Effects_register());
    struct {
        struct Focal_EffectsMesh header;
        struct Focal_EffectsPackedMeshVertex vertices[3];
        uint16_t indices[3];
    } payload = {
        {3, 3, 0}, {{0, 0, 220, 40, 40, 255}, {64, 0, 220, 40, 40, 255}, {0, 64, 220, 40, 40, 255}},
        {0, 1, 2},
    };
    batch.custom_count = batch.span_count = 1;
    batch.spans[0] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE};
    batch.custom[0] = (struct Focal_LayerGLCommand){
        .id = Focal_Effects_drawers.mesh,
        .frame = {
            .scissor = {0, 0, WIDTH, HEIGHT}, .scale_x = 1, .scale_y = 1, .opacity = 1,
            .payload = &payload, .payload_size = sizeof payload.header + sizeof payload.vertices + sizeof payload.indices,
        },
    };
    ASSERT_EQ(0, Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, 0, 0));
    const unsigned int allocations = effect_test_allocations;
    const int buffers = live_buffers;
    for (int i = 0; i < 12; ++i) {
        batch.custom[0].frame.x = i;
        payload.vertices[1].x += 8;
        draw_elements_calls = 0;
        ASSERT_EQ(0, Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, 0, 0));
        EXPECT_EQ(1u, draw_elements_calls);
        EXPECT_EQ(allocations, effect_test_allocations);
        EXPECT_EQ(buffers, live_buffers);
    }
    Focal_LayerGL_destroy(&batch);
}

UTEST(layer_gl, corner_clip_reuses_textures_across_frames_without_leak)
{
    check_result = utest_result;
    allow_anisotropic_scale = 1;
    memset(&batch, 0, sizeof batch);
    Focal_LayerGL_initStorage(&batch);
    Focal_LayerGL_setAllocator(&batch, effect_test_allocate, free);
    live_textures = live_fbos = live_buffers = 0;
    CHECK(Focal_LayerGL_create(&batch) == 0);
    solid(0, 0, WIDTH, HEIGHT, 200, 255);
    batch.custom_count = 2;
    CHECK(Focal_Effects_register() == 0);
    const struct Focal_EffectsCorner corner = {.radii = {16, 16, 16, 16}, .exponent = 2};
    batch.custom[0].id = batch.custom[1].id = (uint32_t)Focal_Effects_drawers.corner;
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .box = {4, 4, 60, 60}, .scissor = {0, 0, WIDTH, HEIGHT},
        .scale_x = 8, .scale_y = 8, .opacity = 1,
        .payload = &corner, .payload_size = sizeof corner,
    };
    batch.custom[1].frame = batch.custom[0].frame;
    batch.custom[1].frame.layer_end = 1;
    batch.span_count = 3;
    batch.spans[0] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = 0};
    batch.spans[1] = (struct Focal_LayerGLSpan){.first = 0, .count = 1, .texture = 0, .clip = {0, 0, WIDTH, HEIGHT}};
    batch.spans[2] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = 1};

    draw_elements_calls = scissor_count = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, 0, 0);
    const int after_first = live_textures;
    CHECK(after_first > 0);
    for (int f = 0; f < 50; ++f) {
        draw_elements_calls = scissor_count = 0;
        Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, 0, 0);
    }
    CHECK(live_textures == after_first);
    Focal_LayerGL_destroy(&batch);
    CHECK(live_textures == 0 && live_fbos == 0 && live_buffers == 0);
    allow_anisotropic_scale = 0;
}

UTEST(layer_gl, nested_blur_restores_parent_and_screen_targets)
{
    check_result = utest_result;
    CHECK(Focal_Effects_register() == 0);
    memset(&batch, 0, sizeof batch);
    Focal_LayerGL_initStorage(&batch);
    Focal_LayerGL_setAllocator(&batch, effect_test_allocate, free);
    CHECK(Focal_LayerGL_create(&batch) == 0);
    const unsigned int begins[] = {0, 2, 3};
    const unsigned int ends[] = {8, 6, 5};
    struct Focal_EffectsBlur blur[3];
    for (unsigned int i = 0; i < 3; ++i) {
        struct Focal_LayerGLCommand *cmd = &batch.custom[i * 2];
        blur[i] = (struct Focal_EffectsBlur){
            .clip = {0, 0, WIDTH, HEIGHT}, .opacity = i == 1 ? 0.0f : 1.0f,
        };
        cmd[0] = (struct Focal_LayerGLCommand){
            .id = (uint32_t)Focal_Effects_drawers.blur,
            .frame = {.scissor = {0, 0, WIDTH, HEIGHT}, .payload = &blur[i], .payload_size = sizeof blur[i]},
        };
        cmd[0].frame.span = begins[i];
        cmd[1] = cmd[0];
        cmd[1].frame.span = ends[i];
        cmd[1].frame.layer_end = 1;
        batch.spans[begins[i]] = (struct Focal_LayerGLSpan){
            .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = i * 2,
        };
        batch.spans[ends[i]] = (struct Focal_LayerGLSpan){
            .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = i * 2 + 1,
        };
    }
    batch.custom_count = 6;
    batch.span_count = 1;
    solid(4, 5, 8, 8, 255, 255);
    batch.span_count = 4;
    solid(16, 17, 8, 8, 255, 255);
    batch.span_count = 7;
    solid(20, 24, 8, 8, 255, 255);
    batch.span_count = 9;
    solid(40, 40, 8, 8, 255, 255);

    draw_elements_calls = scissor_count = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, 0, 0);
    CHECK(draw_elements_calls == 6);
    const unsigned int outer = drawn_targets[0].framebuffer;
    const unsigned int inner = drawn_targets[1].framebuffer;
    CHECK(outer && inner && outer != inner);
    CHECK(drawn_targets[2].framebuffer == outer && drawn_targets[3].framebuffer == outer);
    CHECK(drawn_targets[4].framebuffer == 0 && drawn_targets[5].framebuffer == 0);
    CHECK(drawn_targets[1].viewport.right == 16 && drawn_targets[3].viewport.right == 32);
    CHECK(drawn_targets[1].projection_left == 15 && drawn_targets[1].projection_top == 16);
    CHECK(drawn_targets[3].projection_left == 3 && drawn_targets[3].projection_top == 4);
    CHECK(drawn_targets[1].scissor.left == 0 && drawn_targets[1].scissor.right == 16);
    CHECK(drawn_targets[5].viewport.right == WIDTH && drawn_targets[5].projection_left == 0);
    Focal_LayerGL_destroy(&batch);
}

UTEST(layer_gl, empty_scissor_after_blur_or_saturation_never_draws_unscissored)
{
    check_result = utest_result;
    CHECK(Focal_Effects_register() == 0);
    allow_anisotropic_scale = 1;
    memset(&batch, 0, sizeof batch);
    Focal_LayerGL_initStorage(&batch);
    Focal_LayerGL_setAllocator(&batch, effect_test_allocate, free);
    CHECK(Focal_LayerGL_create(&batch) == 0);
    /* Banded viewport where view_scissor [0..10] does not overlap blur.clip [0..32] (GL y 32..64).
     * begin_blur/end_blur runs run_blur_pyramid_ex (which disables GL_SCISSOR_TEST) and then
     * calls set_rt_scissor on FBO 0 with empty intersection. */
    batch.viewport_width = WIDTH;
    batch.viewport_height = HEIGHT;
    batch.view_scale_width = WIDTH;
    batch.view_band_top = 0;
    batch.view_band_bottom = HEIGHT;
    batch.view_band_height = HEIGHT;
    batch.view_scissor_bottom = 0;
    batch.view_scissor_top = 10;
    solid(0, 0, 16, 16, 255, 255);
    batch.custom_count = 2;
    batch.custom[0].id = (uint32_t)Focal_Effects_drawers.blur;
    const struct Focal_EffectsBlur blur = {
        .sigma_x = 4, .sigma_y = 4, .opacity = 1, .clip = {0, 0, 32, 32},
    };
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .scissor = {0, 0, WIDTH, HEIGHT}, .payload = &blur, .payload_size = sizeof blur,
    };
    batch.custom[1] = batch.custom[0];
    batch.custom[1].frame.layer_end = 1;
    batch.span_count = 3;
    batch.spans[0] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = 0};
    batch.spans[1] = (struct Focal_LayerGLSpan){.first = 0, .count = 1, .texture = 0, .clip = {0, 0, 16, 16}};
    batch.spans[2] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = 1};
    unscissored_draws = 0;
    const struct FM_GLDamage disjoint = {.left = 0, .top = 0, .right = 32, .bottom = 32};
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &disjoint, 0);
    CHECK(unscissored_draws == 0);
    Focal_LayerGL_destroy(&batch);
    allow_anisotropic_scale = 0;
}

UTEST(layer_gl, banded_effects_map_scissors_and_captures_to_band_viewport)
{
    check_result = utest_result;
    allow_anisotropic_scale = 1;
    memset(&batch, 0, sizeof batch);
    Focal_LayerGL_initStorage(&batch);
    Focal_LayerGL_setAllocator(&batch, effect_test_allocate, free);
    CHECK(Focal_LayerGL_create(&batch) == 0);
    batch.viewport_width = 128;
    batch.viewport_height = 96;
    batch.view_scale_width = WIDTH;
    batch.view_band_top = 0;
    batch.view_band_bottom = 32;
    batch.view_band_height = 64;
    batch.viewport_y = 16;
    batch.view_scissor_bottom = 24;
    batch.view_scissor_top = 72;

    batch.custom_count = 1;
    CHECK(Focal_Effects_register() == 0);
    const struct Focal_EffectsBackdrop material = {.param = (8u << 8) | (16u << 16)};
    batch.custom[0].id = (uint32_t)Focal_Effects_drawers.backdrop;
    batch.custom[0].frame = (struct Focal_LayerGLCustomFrame){
        .box = {8, 4, 56, 28}, .scissor = {0, 0, WIDTH, HEIGHT},
        .x = 8, .y = 4, .scale_x = 1, .scale_y = 1, .local_width = 48, .local_height = 24,
        .opacity = 1, .payload = &material, .payload_size = sizeof material,
    };
    batch.span_count = 1;
    batch.spans[0] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE, .first = 0};
    const struct FM_GLDamage band_damage = {.left = 0, .top = 0, .right = WIDTH, .bottom = 32};
    copy_calls = 0;
    scissor_count = 0;
    Focal_LayerGLDraw(&batch, 0, 0, WIDTH, HEIGHT, &band_damage, 0);
    CHECK(copy_calls >= 1);
    CHECK(last_copy.left >= 0 && last_copy.right <= 128);
    CHECK(last_copy.top >= 24 && last_copy.bottom <= 72);
    CHECK(scissor_count >= 1);
    for (unsigned int i = 0; i < scissor_count; ++i) {
        CHECK(scissors[i].left >= 0 && scissors[i].right <= 128);
        CHECK(scissors[i].top >= 24 && scissors[i].bottom <= 72);
    }
    Focal_LayerGL_destroy(&batch);
    allow_anisotropic_scale = 0;
}
