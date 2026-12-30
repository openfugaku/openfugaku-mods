/* The by-name GLES calls (fm_gles.h) against a name table of host routines:
 * nothing forwards before a bind, a table with one name missing binds
 * nothing and names it, a full table forwards every argument with its type
 * (floats, and buffer sizes wider than 32 bits), the observer sees each
 * call's exported name before and after, and the call list is the one
 * lib/xpp-gles uses. */
#include "fm_gles.h"
#include "utest.h"
#include <string.h>

static unsigned int forwarded, clear_mask, target, usage, image_format, image_type;
static intptr_t buffer_offset, buffer_size;
static const void *buffer, *image_pixels;
static float color[4], ortho[6];
static int image[6];
static char order[256];

static unsigned int error(void) { return 0x501; }
static void unused(void) { ++forwarded; }
static void clear(unsigned int mask) { ++forwarded; clear_mask = mask; }
static void clear_color(float r, float g, float b, float a)
{
    ++forwarded;
    color[0] = r; color[1] = g; color[2] = b; color[3] = a;
}
static void orthographic(float l, float r, float b, float t, float n, float f)
{
    ++forwarded;
    ortho[0] = l; ortho[1] = r; ortho[2] = b; ortho[3] = t; ortho[4] = n; ortho[5] = f;
}
static void data(unsigned int t, intptr_t size, const void *bytes, unsigned int u)
{
    ++forwarded; target = t; buffer_size = size; buffer = bytes; usage = u;
}
static void sub_data(unsigned int t, intptr_t offset, intptr_t size, const void *bytes)
{
    ++forwarded; target = t; buffer_offset = offset; buffer_size = size; buffer = bytes;
}
static void tex_sub_image(unsigned int t, int level, int x, int y, int width, int height,
                          unsigned int format, unsigned int type, const void *pixels)
{
    ++forwarded; target = t;
    image[0] = level; image[1] = x; image[2] = y; image[3] = width; image[4] = height;
    image_format = format; image_type = type; image_pixels = pixels;
}
static unsigned int status(unsigned int t) { ++forwarded; target = t; return 0x8cd5; }

enum { ROWS = 64 };
static struct FM_GlesName table[ROWS];
static int rows;

static void row(const char *name, void *routine)
{
    table[rows].name = name;
    table[rows].routine = routine;
    ++rows;
}

/* A firmware table: other entries first, then every call but `without`. */
static void fill(const char *without)
{
    rows = 0;
    row("vgClear", (void *)unused);
    row("eglGetError", (void *)unused);
    if (!without || strcmp(without, "glGetError")) row("glGetError", (void *)error);
#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    if (!without || strcmp(without, exported)) row(exported, \
        !strcmp(exported, "glClear") ? (void *)clear : \
        !strcmp(exported, "glClearColor") ? (void *)clear_color : \
        !strcmp(exported, "glOrthof") ? (void *)orthographic : \
        !strcmp(exported, "glBufferData") ? (void *)data : \
        !strcmp(exported, "glBufferSubData") ? (void *)sub_data : \
        !strcmp(exported, "glTexSubImage2D") ? (void *)tex_sub_image : (void *)unused);
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    if (!without || strcmp(without, exported)) row(exported, (void *)status);
#include "fm_gles_calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
}

static void before(const char *exported)
{
    strcat(order, "<");
    strcat(order, exported);
}
static void after(void) { strcat(order, ">"); }

UTEST(names, binds_all_or_nothing_and_forwards_typed_arguments)
{
    const char bytes[] = "caller-owned input";
    const struct FM_GlesTrace trace = {before, after};
    const intptr_t wide = (intptr_t)1 << (sizeof(intptr_t) * 8 - 2);

    ASSERT_FALSE(FM_Gles_ready());
    gles_clear(0x4000);
    ASSERT_EQ(forwarded, 0u);
    ASSERT_EQ(gles_get_current_error(), 0x502u);

    fill("glBlendFuncSeparateOES");
    ASSERT_EQ(FM_Gles_bind(table, rows), -1);
    ASSERT_STREQ(FM_Gles_missing(), "glBlendFuncSeparateOES");
    ASSERT_FALSE(FM_Gles_ready());
    gles_clear(0x4000);
    ASSERT_EQ(forwarded, 0u);
    fill("glGetError");
    ASSERT_EQ(FM_Gles_bind(table, rows), -1);
    ASSERT_STREQ(FM_Gles_missing(), "glGetError");

    fill(0);
    ASSERT_EQ(FM_Gles_bind(table, rows), 0);
    ASSERT_TRUE(FM_Gles_ready());
    ASSERT_TRUE(FM_Gles_missing() == 0);
    /* The failed binds left one error to report; then the firmware's own. */
    ASSERT_EQ(gles_get_current_error(), 0x501u);

    gles_clear(0x4100);
    ASSERT_EQ(forwarded, 1u);
    ASSERT_EQ(clear_mask, 0x4100u);
    gles_clear_color_float(0.25f, 0.5f, 0.75f, 1.0f);
    ASSERT_EQ(color[0], 0.25f);
    ASSERT_EQ(color[1], 0.5f);
    ASSERT_EQ(color[2], 0.75f);
    ASSERT_EQ(color[3], 1.0f);
    gles_ortho_float(0.0f, 320.0f, 96.0f, 0.0f, -1.0f, 1.0f);
    ASSERT_EQ(ortho[1], 320.0f);
    ASSERT_EQ(ortho[2], 96.0f);
    ASSERT_EQ(ortho[4], -1.0f);
    ASSERT_EQ(ortho[5], 1.0f);
    gles_buffer_data(0x8892, wide, bytes, 0x88e8);
    ASSERT_EQ(target, 0x8892u);
    ASSERT_TRUE(buffer_size == wide);
    ASSERT_TRUE(buffer == bytes);
    ASSERT_EQ(usage, 0x88e8u);
    gles_buffer_sub_data(0x8893, wide + 3, 48, bytes + 1);
    ASSERT_EQ(target, 0x8893u);
    ASSERT_TRUE(buffer_offset == wide + 3);
    ASSERT_TRUE(buffer_size == 48);
    ASSERT_TRUE(buffer == bytes + 1);
    gles_tex_sub_image2d(0x0de1, 0, 8, 16, 24, 32, 0x1906, 0x1401, bytes);
    ASSERT_EQ(image[1], 8);
    ASSERT_EQ(image[2], 16);
    ASSERT_EQ(image[3], 24);
    ASSERT_EQ(image[4], 32);
    ASSERT_EQ(image_format, 0x1906u);
    ASSERT_EQ(image_type, 0x1401u);
    ASSERT_TRUE(image_pixels == bytes);
    ASSERT_EQ(gles_check_framebuffer_status(0x8d40), 0x8cd5u);
    ASSERT_EQ(target, 0x8d40u);
    ASSERT_EQ(forwarded, 7u);

    FM_Gles_setTrace(&trace);
    gles_clear(1);
    ASSERT_EQ(gles_check_framebuffer_status(2), 0x8cd5u);
    ASSERT_EQ(gles_get_current_error(), 0x501u);
    ASSERT_STREQ(order, "<glClear><glCheckFramebufferStatusOES>");
    FM_Gles_setTrace(0);
    gles_clear(1);
    ASSERT_STREQ(order, "<glClear><glCheckFramebufferStatusOES>");
}

/* The renderer is one source for every body, so both dispatches must offer
 * the same calls. */
UTEST(names, lists_the_calls_of_the_xpp_dispatch)
{
    static const char *const ours[] = {
#define FM_GLES_VOID(symbol, exported, parameters, arguments) #symbol, exported,
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) #symbol, exported,
#include "fm_gles_calls.inc"
    };
    static const char *const theirs[] = {
#include "calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
    };
    unsigned int i;
    ASSERT_EQ(sizeof ours / sizeof ours[0], 2u * 52u);
    ASSERT_EQ(sizeof ours, sizeof theirs);
    for (i = 0; i < sizeof ours / sizeof ours[0]; ++i)
        ASSERT_STREQ(ours[i], theirs[i]);
}

UTEST_MAIN()
