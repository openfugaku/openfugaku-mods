#include "x70mod.h"
#include "api.h"
#include "x70_egl.h"
#include "fm_gl_display.h"
#include "x70_gles.h"
#include "x70_menu.h"
#include "x70_vectors.h"
#include "x70_icons.h"

#define PROBE_GL_FRAMEBUFFER 0x8d40
#define PROBE_GL_COLOR_ATTACHMENT0 0x8ce0
#define PROBE_GL_FRAMEBUFFER_COMPLETE 0x8cd5
#define PROBE_GL_RGBA 0x1908
#define PROBE_GL_PACK_ALIGNMENT 0x0d05
#define PROBE_PIXEL_BYTES (X70_VECTORS_PAGE * X70_VECTORS_PAGE * 4u)

struct x70_icons_probe_result {
    volatile unsigned int queued, opened, drawn, closed;
    volatile int error;
    volatile unsigned int framebuffer_status, texture, gl_error;
};

X70_SHARED struct x70_icons_probe_result x70_icons_probe_result;
X70_SHARED struct x70_vectors x70_icons_probe_cache;
X70_SHARED unsigned char x70_icons_probe_pixels[PROBE_PIXEL_BYTES]
    __attribute__((aligned(128)));

static const unsigned int icon_ids[] = {
    X70_ICON_CAMERA, X70_ICON_WRENCH,
};
static const unsigned int icon_heights[] = {36};
static unsigned int framebuffer;

static int create_view(void *context)
{
    (void)context;
    x70_vectors_init(&x70_icons_probe_cache, X70_VECTORS_PAGE, X70_VECTORS_RGBA8);
    x70_icons_probe_result.opened = 1;
    return 0;
}

static void draw_view(void *context, unsigned int now_ms)
{
    unsigned int i;
    int result = 0;
    (void)context;
    (void)now_ms;
    if (x70_icons_probe_result.drawn) return;

    for (i = 0; i < sizeof icon_heights / sizeof icon_heights[0]; ++i) {
        result = x70_icons_ensure(&x70_icons_probe_cache, icon_ids,
            sizeof icon_ids / sizeof icon_ids[0], icon_heights[i]);
        if (result) break;
    }
    if (result) {
        x70_icons_probe_result.error = result;
        x70_icons_probe_result.drawn = 1;
        return;
    }

    x70_icons_probe_result.texture = x70_icons_probe_cache.textures[0];
    gles_gen_framebuffers(1, &framebuffer);
    gles_bind_framebuffer(PROBE_GL_FRAMEBUFFER, framebuffer);
    gles_framebuffer_texture2d(PROBE_GL_FRAMEBUFFER,
        PROBE_GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
        x70_icons_probe_cache.textures[0], 0);
    x70_icons_probe_result.framebuffer_status =
        gles_check_framebuffer_status(PROBE_GL_FRAMEBUFFER);
    if (x70_icons_probe_result.framebuffer_status ==
        PROBE_GL_FRAMEBUFFER_COMPLETE) {
        gles_pixel_store(PROBE_GL_PACK_ALIGNMENT, 1);
        gles_read_pixels(0, 0, X70_VECTORS_PAGE, X70_VECTORS_PAGE,
                         PROBE_GL_RGBA, GL_UNSIGNED_BYTE,
                         x70_icons_probe_pixels);
        gles_finish();
    }
    x70_icons_probe_result.gl_error = gles_get_current_error();
    gles_bind_framebuffer(PROBE_GL_FRAMEBUFFER, 0);
    if (framebuffer) gles_delete_framebuffers(1, &framebuffer);
    framebuffer = 0;
    x70_icons_probe_result.drawn = 1;
}

static void destroy_view(void *context)
{
    (void)context;
    x70_vectors_destroy(&x70_icons_probe_cache);
    x70_icons_probe_result.closed = 1;
}

static X70_SHARED struct FM_GLDisplay probe_display;
static struct FM_GLView probe_view = {
    .create = create_view,
    .draw = draw_view,
    .destroy = destroy_view,
};

static void open_view(void)
{
    x70_icons_probe_result.queued = 1;
    struct FM_GLContextConfig config = {0};
    config.depth_bits = probe_view.depth_bits;
    config.command_bytes = 0x50000;
    int result = FM_GLDisplay_open(&probe_display, &probe_view, &config, 0, 0);
    if (result) x70_icons_probe_result.error = result;
}

static void close_view(void)
{
    FM_GLDisplay_close(&probe_display);
}

__attribute__((section(".text.x70mod_runtime")))
int x70_icons_probe_open(void)
{
    int result;
    x70_icons_probe_result = (struct x70_icons_probe_result){0};
    result = x70_menu_post(open_view);
    x70_icons_probe_result.queued = result ? (unsigned int)result : 1;
    return result;
}

__attribute__((section(".text.x70mod_runtime")))
int x70_icons_probe_close(void)
{
    return x70_menu_post(close_view);
}

__attribute__((section(".text.x70mod_runtime")))
int x70_icons_probe_state(void)
{
    return (int)FM_GLDisplay_state(&probe_display);
}
