#include "xpp_gles.h"
#include "utest.h"
#include <string.h>

static const char *missing = "glCheckFramebufferStatusOES";
static unsigned int lookups, forwarded, clear_mask, target, usage;
static int buffer_size;
static const void *buffer;
static float color[4];
static int image[6];
static unsigned int image_format, image_type;
static const void *image_pixels;

static unsigned int error(void) { return 0x501; }
static void unused(void) { ++forwarded; }
static void clear(unsigned int mask) { ++forwarded; clear_mask = mask; }
static void clear_color(float r, float g, float b, float a)
{
    ++forwarded;
    color[0] = r; color[1] = g; color[2] = b; color[3] = a;
}
static void data(unsigned int t, int size, const void *bytes, unsigned int u)
{
    ++forwarded; target = t; buffer_size = size; buffer = bytes; usage = u;
}
static void tex_image(unsigned int t, int level, int internal, int width,
                      int height, int border, unsigned int format,
                      unsigned int type, const void *pixels)
{
    ++forwarded; target = t;
    image[0] = level; image[1] = internal; image[2] = width;
    image[3] = height; image[4] = border;
    image_format = format; image_type = type; image_pixels = pixels;
}
static unsigned int status(unsigned int t) { ++forwarded; target = t; return 0x8cd5; }

void *egl_get_proc_address(const char *name)
{
    ++lookups;
    if (missing && !strcmp(name, missing)) return 0;
    if (!strcmp(name, "glGetError")) return (void *)error;
    if (!strcmp(name, "glClear")) return (void *)clear;
    if (!strcmp(name, "glClearColor")) return (void *)clear_color;
    if (!strcmp(name, "glBufferData")) return (void *)data;
    if (!strcmp(name, "glTexImage2D")) return (void *)tex_image;
    if (!strcmp(name, "glCheckFramebufferStatusOES")) return (void *)status;
    /* These entries establish presence only; this test does not call them. */
    return (void *)unused;
}

UTEST(dispatch, missing_export_retry_and_typed_forwarding)
{
    const char bytes[] = "caller-owned input";
    ASSERT_FALSE(FM_gles_ready());
    gles_clear(0x4000);
    ASSERT_EQ(forwarded, 0u);
    ASSERT_EQ(gles_get_current_error(), 0x502u);
    ASSERT_EQ(FM_gles_initialize(), -1);
    ASSERT_STREQ(FM_gles_missing_export(), missing);
    ASSERT_FALSE(FM_gles_ready());
    gles_clear(0x100);
    ASSERT_EQ(forwarded, 0u);
    ASSERT_EQ(gles_check_framebuffer_status(0x8d40), 0u);
    ASSERT_EQ(gles_get_current_error(), 0x502u);

    missing = 0;
    ASSERT_EQ(FM_gles_initialize(), 0);
    ASSERT_TRUE(FM_gles_ready());
    ASSERT_TRUE(FM_gles_missing_export() == 0);
    unsigned int before = lookups;
    ASSERT_EQ(FM_gles_initialize(), 0);
    ASSERT_EQ(lookups, before);
    gles_clear(0x4100);
    ASSERT_EQ(clear_mask, 0x4100u);
    gles_clear_color_float(0.25f, 0.5f, 0.75f, 1.0f);
    ASSERT_EQ(color[0], 0.25f); ASSERT_EQ(color[1], 0.5f);
    ASSERT_EQ(color[2], 0.75f); ASSERT_EQ(color[3], 1.0f);
    gles_buffer_data(0x8892, -7, bytes, 0x88e4);
    ASSERT_EQ(target, 0x8892u); ASSERT_EQ(buffer_size, -7);
    ASSERT_TRUE(buffer == bytes); ASSERT_EQ(usage, 0x88e4u);
    gles_tex_image2d(0xde1, 2, 0x1908, 32, 16, 0, 0x1908, 0x1401, bytes);
    ASSERT_EQ(target, 0xde1u); ASSERT_EQ(image[0], 2); ASSERT_EQ(image[1], 0x1908);
    ASSERT_EQ(image[2], 32); ASSERT_EQ(image[3], 16); ASSERT_EQ(image[4], 0);
    ASSERT_EQ(image_format, 0x1908u); ASSERT_EQ(image_type, 0x1401u);
    ASSERT_TRUE(image_pixels == bytes);
    ASSERT_EQ(gles_check_framebuffer_status(0x8d40), 0x8cd5u);
    ASSERT_EQ(target, 0x8d40u);
    ASSERT_EQ(gles_get_current_error(), 0x501u);
    ASSERT_EQ(forwarded, 5u);
}

UTEST_MAIN()
