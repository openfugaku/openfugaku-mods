/* How early a GL display can draw: at FM_BootScreenOn (flashloader task) post
 * an open to the UI task, then draw one frame with no stock assets: a clear,
 * a filled rectangle and a line of lib/bitmap-font text, all scissored
 * clears. The host test reads the result words and timestamps each change. */
#include "x70mod.h"
#include "api.h"
#include "fm_event.h"
#include "fm_gl_display.h"
#include "x70_gles.h"
#include "x70_menu.h"
#include "fm_bitmap_font.h"

#define PROBE_GL_SCISSOR_TEST 0x0c11
#define WIDTH 720
#define HEIGHT 480

struct gl_display_early_probe_result {
    volatile unsigned int screen_on, post_result, queued, open_called;
    volatile int open_result;
    volatile unsigned int created, drawn, presented, after_present, state, gl_error;
    volatile unsigned int boot_background;
};

X70_SHARED struct gl_display_early_probe_result gl_display_early_probe_result;

static void fill(int x, int y, int w, int h, float r, float g, float b, float a)
{
    gles_scissor(x, HEIGHT - y - h, w, h);
    gles_clear_color_float(r, g, b, a);
    gles_clear(GL_COLOR_BUFFER_BIT);
}

static void text(const char *s, int x, int y, int scale)
{
    for (; *s; ++s, x += 6 * scale) {
        const unsigned char *rows = FM_bitmapFontRows(*s);
        int row, column;
        for (row = 0; row < FM_BITMAP_FONT_ROWS; ++row)
            for (column = 0; column < 5; ++column)
                if (rows[row] & (0x10u >> column))
                    fill(x + column * scale, y + row * scale, scale, scale, 1, 1, 1, 1);
    }
}

static int create_view(void *context)
{
    (void)context;
    gl_display_early_probe_result.created = 1;
    return 0;
}

static void draw_view(void *context, unsigned int now_ms)
{
    (void)context;
    (void)now_ms;
    gles_clear_color_float(0, 0, 0, 0);
    gles_clear(GL_COLOR_BUFFER_BIT);
    gles_enable(PROBE_GL_SCISSOR_TEST);
    fill(12, 12, 156, 40, 0.35f, 0.2f, 0.8f, 0.85f);
    text("BOOT", 24, 22, 3);
    gles_disable(PROBE_GL_SCISSOR_TEST);
    gl_display_early_probe_result.gl_error = gles_get_current_error();
    ++gl_display_early_probe_result.drawn;
}

static void presented(void *context)
{
    (void)context;
    ++gl_display_early_probe_result.presented;
}

static void after_present(void *context)
{
    (void)context;
    ++gl_display_early_probe_result.after_present;
}

static X70_SHARED struct FM_GLDisplay probe_display;
static struct FM_GLView probe_view = {
    .create = create_view,
    .draw = draw_view,
    .presented = presented,
    .after_present = after_present,
};

static void open_view(void)
{
    struct FM_GLContextConfig config = {0};
    gl_display_early_probe_result.queued = 1;
    config.command_bytes = 0x50000;
    gl_display_early_probe_result.open_result =
        FM_GLDisplay_open(&probe_display, &probe_view, &config, 0, 0);
    gl_display_early_probe_result.open_called = 1;
    gl_display_early_probe_result.state = (unsigned int)FM_GLDisplay_state(&probe_display);
    if (!gl_display_early_probe_result.open_result) FM_GLDisplay_requestFrame(&probe_display);
}

static void screen_on(void)
{
    gl_display_early_probe_result.screen_on = 1;
    gl_display_early_probe_result.post_result = (unsigned int)x70_menu_post(open_view) + 1u;
}
FM_ON(FM_BootScreenOn, screen_on);

static void boot_background(void) { gl_display_early_probe_result.boot_background = 1; }
FM_ON(FM_BootBackground, boot_background);
