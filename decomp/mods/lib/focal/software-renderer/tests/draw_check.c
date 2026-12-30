#include "focal_software_renderer.h"
#include "utest.h"
#include <string.h>

static struct Focal_LayerGL batch;

static int paint_pixel(const struct Focal_LayerGLCustomFrame *frame,
                       const struct Focal_SoftwareDrawContext *context)
{
    if (frame->width != 2 || frame->height != 1 || frame->span != 1) return -1;
    memcpy(*context->target + 4, frame->payload, 4);
    return 0;
}

static int draw_gl_only(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    (void)context;
    (void)frame;
    return 0;
}

UTEST(software_renderer, dispatches_registered_pixel_drawers)
{
    const int gl_only = Focal_LayerGL_registerCustom(
        &(struct Focal_LayerGLCustom){.draw = draw_gl_only});
    const int pixels = Focal_LayerGL_registerCustom(
        &(struct Focal_LayerGLCustom){.draw = draw_gl_only});
    ASSERT_GT(gl_only, 0);
    ASSERT_GT(pixels, 0);
    ASSERT_EQ(0, Focal_Software_setDrawer(pixels, &(struct Focal_SoftwareDrawer){.draw = paint_pixel}));
    Focal_LayerGL_customEnable(gl_only, 1);
    Focal_LayerGL_customEnable(pixels, 1);

    const unsigned char clear[] = {10, 20, 30, 255}, pixel[] = {50, 60, 70, 255};
    unsigned char rendered[8];
    batch.span_count = batch.custom_count = 2;
    batch.spans[0] = (struct Focal_LayerGLSpan){.texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE};
    batch.spans[1] = (struct Focal_LayerGLSpan){.first = 1, .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE};
    batch.custom[0] = (struct Focal_LayerGLCommand){.id = (uint32_t)gl_only};
    batch.custom[1] = (struct Focal_LayerGLCommand){.id = (uint32_t)pixels,
        .frame = {.span = 1, .batch = &batch, .payload = pixel, .payload_size = sizeof pixel}};

    ASSERT_EQ(0, Focal_Software_draw(&batch, 0, 0, 0, rendered, 2, 1, clear));
    EXPECT_EQ(0, memcmp(rendered, clear, sizeof clear));
    EXPECT_EQ(0, memcmp(rendered + 4, pixel, sizeof pixel));
    Focal_LayerGL_customEnable(gl_only, 0);
    Focal_LayerGL_customEnable(pixels, 0);
}

UTEST_MAIN()
