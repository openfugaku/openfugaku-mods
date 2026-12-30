#include "x70mod.h"
#include "api.h"
#include "x70_egl.h"
#include "fm_gl_display.h"
#include "x70_gles.h"
#include "x70_menu.h"
#include "x70_vectors.h"
#include "graphics/openvg/vglib/render_state.h"

#define PROBE_GL_FRAMEBUFFER 0x8d40
#define PROBE_GL_COLOR_ATTACHMENT0 0x8ce0
#define PROBE_GL_FRAMEBUFFER_COMPLETE 0x8cd5
#define PROBE_GL_RGBA 0x1908
#define PROBE_GL_PACK_ALIGNMENT 0x0d05
#define PROBE_PIXEL_BYTES (X70_VECTORS_PAGE * X70_VECTORS_PAGE * 4u)

struct x70_vectors_probe_result {
    volatile unsigned int queued, opened, drawn, closed;
    volatile int error, repeat_error;
    volatile unsigned int framebuffer_status, elapsed_ms, texture;
    volatile unsigned int gl_error;
    volatile unsigned int read_page;
};

X70_SHARED struct x70_vectors_probe_result x70_vectors_probe_result;
X70_SHARED struct x70_vectors x70_vectors_probe_cache;
X70_SHARED unsigned char x70_vectors_probe_pixels[PROBE_PIXEL_BYTES]
    __attribute__((aligned(128)));

static const unsigned int vector_ids[] = {
    0xff00036au, 0xff00036bu, 0xff00036cu, 0xff00036du,
    0xff00036eu, 0xff000377u, 0xff000378u, 0xff000379u,
};
static unsigned int framebuffer;
X70_SHARED unsigned int x70_vectors_probe_inherited_state, x70_vectors_probe_restored_state;

/* Give the resident VG context the state a native editor can leave behind.
 * Its current pbuffer is private to this probe; restore the GLES binding. */
static int inherited_state(int enabled)
{
    unsigned int display = egl_get_current_display_handle();
    void *context = (void *)(unsigned int)egl_query_current_backend_value();
    void *draw = egl_get_current_surface_handle(0x3059);
    void *read = egl_get_current_surface_handle(0x305a);
    int rectangles[] = {0, 0, 1, 1};
    static const float transform[8] = {0};
    if (!egl_make_current(display, 0, 0, 0) || !egl_bind_client_api(0x30a1) ||
        !egl_make_current((unsigned int)render_state.egl_display,
            x70_vectors_probe_cache.surface, x70_vectors_probe_cache.surface,
            (void *)(unsigned int)render_state.egl_context)) return -1;
    int state = (vgc_get_integer(0x1131) ? 1 : 0) |
        (vgc_get_integer(0x1170) ? 2 : 0) | (vgc_get_integer(0x1130) ? 4 : 0);
    vgc_set_integer_vector(0x1106, 4, rectangles);
    vgc_set_float_vector(0x1171, 8, transform);
    vgc_set_integer(0x1131, enabled);
    vgc_set_integer(0x1170, enabled);
    vgc_set_integer(0x1130, enabled);
    if (!egl_make_current((unsigned int)render_state.egl_display, 0, 0, 0) ||
        !egl_bind_client_api(0x30a0) || !egl_make_current(display, draw, read, context)) return -1;
    return state;
}

static int create_view(void *context)
{
    (void)context;
    x70_vectors_init(&x70_vectors_probe_cache, X70_VECTORS_PAGE, X70_VECTORS_RGBA8);
    x70_vectors_probe_result.opened = 1;
    return 0;
}

static void draw_view(void *context, unsigned int now_ms)
{
    unsigned int start_ms = (unsigned int)dispatch_elapsed_milliseconds(0);
    unsigned int page;
    int result;
    (void)context;
    (void)now_ms;
    if (x70_vectors_probe_result.drawn) return;

    if (x70_vectors_probe_inherited_state) {
        result = x70_vectors_ensure(&x70_vectors_probe_cache, vector_ids, 1, 72);
        if (result || inherited_state(1) < 0) {
            x70_vectors_probe_result.error = -2;
            x70_vectors_probe_result.drawn = 1;
            return;
        }
    }
    result = x70_vectors_ensure(&x70_vectors_probe_cache, vector_ids,
                                sizeof vector_ids / sizeof vector_ids[0], 72);
    if (x70_vectors_probe_inherited_state)
        x70_vectors_probe_restored_state = (unsigned int)inherited_state(0);
    x70_vectors_probe_result.elapsed_ms =
        (unsigned int)dispatch_elapsed_milliseconds(0) - start_ms;
    if (result) {
        x70_vectors_probe_result.error = result;
        x70_vectors_probe_result.drawn = 1;
        return;
    }
    x70_vectors_probe_result.repeat_error =
        x70_vectors_ensure(&x70_vectors_probe_cache, vector_ids,
                           sizeof vector_ids / sizeof vector_ids[0], 72);
    x70_vectors_probe_result.texture = x70_vectors_probe_cache.textures[0];
    page = x70_vectors_probe_result.read_page;
    if (page >= X70_VECTORS_PAGES ||
        !x70_vectors_probe_cache.textures[page]) {
        x70_vectors_probe_result.error = -1;
        x70_vectors_probe_result.drawn = 1;
        return;
    }

    gles_gen_framebuffers(1, &framebuffer);
    gles_bind_framebuffer(PROBE_GL_FRAMEBUFFER, framebuffer);
    gles_framebuffer_texture2d(PROBE_GL_FRAMEBUFFER,
        PROBE_GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
        x70_vectors_probe_cache.textures[page], 0);
    x70_vectors_probe_result.framebuffer_status =
        gles_check_framebuffer_status(PROBE_GL_FRAMEBUFFER);
    if (x70_vectors_probe_result.framebuffer_status ==
        PROBE_GL_FRAMEBUFFER_COMPLETE) {
        gles_pixel_store(PROBE_GL_PACK_ALIGNMENT, 1);
        gles_read_pixels(0, 0, X70_VECTORS_PAGE, X70_VECTORS_PAGE,
                         PROBE_GL_RGBA, GL_UNSIGNED_BYTE,
                         x70_vectors_probe_pixels);
        gles_finish();
    }
    x70_vectors_probe_result.gl_error = gles_get_current_error();
    gles_bind_framebuffer(PROBE_GL_FRAMEBUFFER, 0);
    if (framebuffer) gles_delete_framebuffers(1, &framebuffer);
    framebuffer = 0;
    x70_vectors_probe_result.drawn = 1;
}

static void destroy_view(void *context)
{
    (void)context;
    x70_vectors_destroy(&x70_vectors_probe_cache);
    x70_vectors_probe_result.closed = 1;
}

static X70_SHARED struct FM_GLDisplay probe_display;
static struct FM_GLView probe_view = {
    .create = create_view,
    .draw = draw_view,
    .destroy = destroy_view,
};

static void open_view(void)
{
    x70_vectors_probe_result.queued = 1;
    struct FM_GLContextConfig config = {0};
    config.depth_bits = probe_view.depth_bits;
    config.command_bytes = 0x50000;
    int result = FM_GLDisplay_open(&probe_display, &probe_view, &config, 0, 0);
    if (result) x70_vectors_probe_result.error = result;
}

static void close_view(void)
{
    FM_GLDisplay_close(&probe_display);
}

__attribute__((section(".text.x70mod_runtime")))
int x70_vectors_probe_open(void)
{
    int result;
    x70_vectors_probe_result = (struct x70_vectors_probe_result){0};
    result = x70_menu_post(open_view);
    x70_vectors_probe_result.queued = result ? (unsigned int)result : 1;
    return result;
}

__attribute__((section(".text.x70mod_runtime")))
int x70_vectors_probe_close(void)
{
    return x70_menu_post(close_view);
}

__attribute__((section(".text.x70mod_runtime")))
int x70_vectors_probe_state(void)
{
    return (int)FM_GLDisplay_state(&probe_display);
}

__attribute__((section(".text.x70mod_runtime")))
int x70_vectors_probe_overflow(void)
{
    /* The second stock canvas scales to 608 pixels at height 72. */
    unsigned int ids[] = {0xff00037au, 0xff0002a0u};
    unsigned int count = x70_vectors_probe_cache.count;
    int result = x70_vectors_ensure(&x70_vectors_probe_cache, ids, 2, 72);
    return result == -1 && x70_vectors_probe_cache.count == count &&
        !x70_vectors_find(&x70_vectors_probe_cache, ids[0], 72) &&
        !x70_vectors_find(&x70_vectors_probe_cache, ids[1], 72) ? 0 : -1;
}

__attribute__((section(".text.x70mod_runtime")))
int x70_vectors_probe_request(void)
{
    FM_GLDisplay_requestFrame(&probe_display);
    return 0;
}
