#include "x70mod.h"
#include "api.h"
#include "x70_compositor.h"

enum { PITCH = 512, WIDTH = 480, TALL = 960, HEADER = 64 };
X70_SHARED unsigned int compositor_test_pixels[PITCH * TALL];
X70_SHARED unsigned int compositor_test_header[WIDTH * HEADER];
X70_SHARED unsigned int compositor_test_frames, compositor_test_time;
X70_SHARED unsigned int compositor_test_close_frame, compositor_test_end_time;
X70_SHARED unsigned int compositor_test_waiters;
static X70_SHARED int body, header;

void compositor_test_waiter(void) { ++compositor_test_waiters; }
int compositor_test_request(void)
{
    return vglib_schedule_animation(0, compositor_test_waiter);
}
int compositor_test_change_osd(void)
{
    static char text[] = "SESSION UPDATE";
    overlay_set_aux_text(text, 12, 2, 0, 8);
    return 0;
}
void compositor_test_frame(unsigned int now, void *context)
{
    struct x70_compositor_view list = {120, 0, 0, 0, WIDTH, 480, 128, 1};
    struct x70_compositor_view fixed = {120, 0, 0, 0, WIDTH, HEADER, 128, 1};
    unsigned int elapsed;
    (void)context;
    if (!compositor_test_frames) compositor_test_time = now;
    elapsed = now - compositor_test_time;
    list.source_y = elapsed / 2;
    if (list.source_y > TALL - 480) list.source_y = TALL - 480;
    x70_compositor_layer_set(body, &list);
    x70_compositor_layer_set(header, &fixed);
    ++compositor_test_frames;
    compositor_test_end_time = now;
    if (compositor_test_close_frame && compositor_test_frames >= compositor_test_close_frame)
        x70_compositor_close();
}
int compositor_test_start(void)
{
    unsigned int x, y;
    for (y = 0; y < TALL; ++y)
        for (x = 0; x < PITCH; ++x) {
            unsigned int row = y / 64;
            unsigned int color = ((40 + row * 13) << 24) | ((180 - row * 7) << 16) |
                ((60 + row * 11) << 8) | 0xffU;
            if (y % 64 < 3 || (x >= 20 && x < 20 + (row + 1) * 20 &&
                               y % 64 >= 20 && y % 64 < 36)) color = 0xeeeeeeffU;
            compositor_test_pixels[y * PITCH + x] = color;
        }
    for (y = 0; y < HEADER; ++y)
        for (x = 0; x < WIDTH; ++x)
            compositor_test_header[y * WIDTH + x] =
                (y == HEADER - 1 || (y >= 22 && y < 42 && x >= 24 && x < 240)) ?
                0xeeeeeeffU : 0x202838ffU;
    body = x70_compositor_layer_create(compositor_test_pixels, PITCH * 4, WIDTH, TALL);
    header = x70_compositor_layer_create(compositor_test_header, WIDTH * 4, WIDTH, HEADER);
    if (body < 0 || header < 0) return -1;
    compositor_test_frames = 0;
    return x70_compositor_open(720, 480, compositor_test_frame, 0);
}
/* The stock output apply hook is file-internal; the probe retains it for tests. */
void x70_compositor_apply_saved(unsigned int engine);

/* Retain the public API entries for DriverHarness calls. */
static const void * const api[] = {
    x70_compositor_open, x70_compositor_close, x70_compositor_state,
    x70_compositor_output_stopped, x70_compositor_withhold_redraw,
    x70_compositor_post_render,
    x70_compositor_retain_timing, x70_compositor_release_timing,
    x70_compositor_scanout_uses,
    x70_compositor_present_bitmaps,
    x70_compositor_observe_frame_complete, x70_compositor_bitmap_in_use,
    x70_compositor_layer_create, x70_compositor_layer_set, x70_compositor_layer_destroy,
    x70_compositor_layer_contents,
    compositor_test_start, compositor_test_waiter, compositor_test_request,
    x70_compositor_note_stock_commit,
    compositor_test_change_osd, x70_compositor_manual_windows,
    x70_compositor_hold_stock_output, x70_compositor_apply_saved,
    x70_compositor_observe_commit, x70_compositor_register_stock_prepare,
    x70_compositor_capture_stock
};
__attribute__((section(".text.x70mod_runtime")))
unsigned int compositor_test_api(unsigned int index)
{
    return index < sizeof(api) / sizeof(api[0]) ? (unsigned int)api[index] : 0;
}
