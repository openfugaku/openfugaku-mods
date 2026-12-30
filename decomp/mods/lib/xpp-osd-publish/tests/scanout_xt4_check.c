/* scanout_xt4_212.c against a fake publisher, GPU, clock and display: whatever copies a frame (the
 * GPU, solid or with a live page's alpha, the CPU after a refusal), the buffer the controller is
 * given holds that whole frame, and nothing is written into a buffer the controller still scans. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xpp_osd_publish.h"

#define WIDTH 900u
#define HEIGHT 600u
#define STRIDE 912u
#define WORDS (STRIDE * HEIGHT)
#define REFRESH_US 16683u
/* The controller's registers change this long after a programming; its event for "the old buffer is
 * free" follows within the blanking. */
#define TAKES_US 1300u

static unsigned int frame_buffers[2][WORDS];
static unsigned int xpp_gl_surface[WORDS]; /* what the renderer drew: a tiled surface on the body, rows here */
static unsigned int tick_sleep(unsigned long ticks);
#define XT4_FRAME_BUFFERS frame_buffers
#define XT4_BUFFER_ADDRESS(buffer) (0x1000u + (buffer))
#define _tx_thread_sleep tick_sleep
static void *copied_buffer(void *to, const void *from, size_t bytes);
#define memcpy copied_buffer
#include "../xp4/scanout_xt4_212.c"
#undef memcpy

/* ---- the publisher (publish.c), as far as the scanout sees it */
volatile unsigned char ui_mode = 3;
unsigned char *xpp_osd_publish_staging;
unsigned int xpp_osd_publish_lazy, xpp_osd_publish_unpublished_redraws;
unsigned int xpp_osd_publish_force_opaque, xpp_osd_publish_live_image, xpp_osd_publish_live_frame;
unsigned int xpp_osd_publish_row[WIDTH];
volatile unsigned int xpp_osd_publish_active_record, xpp_osd_publish_copied_record,
    xpp_osd_publish_copied_buffer_record, xpp_osd_publish_copy_count_record,
    xpp_osd_publish_paint_rows_record[4], xpp_osd_publish_paint_skipped_record;
static unsigned int published, sequence_counter, locked, window_ours = 1, reports, passes, recorded;
static unsigned int lock_taken;                          /* another task has the lock at the next try */
int xpp_osd_publish_xt4_window_ours(void) { return (int)window_ours; }
static unsigned int window_given;
unsigned int xpp_osd_publish_xt4_window_given(void) { return window_given; }
int xpp_osd_publish_try_lock(void)
{
    if (locked || lock_taken) { lock_taken = 0; return 0; }
    return locked = 1;
}
void xpp_osd_publish_unlock(void) { assert(locked); locked = 0; }
void xpp_osd_publish_stamp(unsigned int stage) { (void)stage; }
void xpp_osd_publish_copy_words(unsigned int *to, const unsigned int *from, unsigned int count) { memcpy(to, from, count * 4u); }
int xpp_osd_publish_mode_supported(unsigned int mode) { return (mode == 3 || mode == 5) && window_ours; }
unsigned int xpp_osd_publish_is_active(void) { return xpp_osd_publish_active_record; }
unsigned int xpp_osd_publish_published_sequence(void) { return published; }
unsigned int xpp_osd_publish_xp4_output_key(void) { return 1; }
unsigned int xpp_osd_publish_output_handoff_observe(unsigned int mode, unsigned int key) { (void)mode; (void)key; return 1; }
void xpp_osd_publish_output_handoff_on_copy(unsigned int mode, unsigned int sequence, unsigned int key, unsigned int generation)
{ (void)mode; (void)sequence; (void)key; (void)generation; }
void xpp_osd_publish_on_frame_commit(unsigned int mode, unsigned int key) { (void)mode; (void)key; }
void xpp_osd_publish_on_frame_shown(unsigned int mode, unsigned int key) { (void)mode; (void)key; }
void xpp_osd_publish_redraw_complete(void) {}
/* The CPU copy's viewfinder path, which no check here takes; a linker that keeps unused code asks for it. */
int xpp_osd_publish_stretch_viewfinder(unsigned int lazy, unsigned int *pixels, unsigned int width,
                                       unsigned int height, unsigned int stride)
{
    (void)lazy; (void)pixels; (void)width; (void)height; (void)stride;
    abort();
}
void xpp_osd_publish_output_observed(unsigned int mode) { (void)mode; ++reports; }
int xpp_osd_publish_request_redraw(void)
{
    if (!xpp_osd_publish_scanout_reports_refresh()) ++passes;
    return XPP_OSD_PUBLISH_OK;
}

/* ---- the display: programmed once a refresh, with what the scanout gives */
static unsigned long long now_us = 5000000u;
static unsigned int display_on = 1, viewfinder, given, scanned;
static unsigned long long next_programming = 5000000u, given_at;
/* Stock's clock. In the display's interrupt the tick may have been held back: then it reads 10 ms low. */
static unsigned int in_interrupt, low_readings;
int dispatch_get_milliseconds(int *milliseconds)
{
    *milliseconds = (int)(now_us / 1000u);
    if (in_interrupt && now_us % 10000u < 400u) { *milliseconds -= 10; ++low_readings; }
    return 0;
}

/* The buffers the controller may read: the last one given, and the one before until it is left. */
static int is_scanned(unsigned int buffer)
{
    if (!display_on) return 0;
    if (given == 0x1000u + buffer) return 1;
    return scanned == 0x1000u + buffer && now_us - given_at < TAKES_US;
}

static void program(void)
{
    unsigned int address;
    in_interrupt = 1;
    address = viewfinder ? xpp_osd_publish_xt4_surface(1280, 960, 1280) :
                           xpp_osd_publish_xt4_surface(WIDTH, HEIGHT, STRIDE);
    in_interrupt = 0;
    if (address != given) {
        scanned = given;
        given = address;
        given_at = now_us;
    }
}

static void pass_time(unsigned int us)
{
    unsigned long long end = now_us + us;
    while (display_on && next_programming <= end) {
        now_us = next_programming;
        next_programming += REFRESH_US;
        program();
    }
    now_us = end;
}

static unsigned int sleeps;
static unsigned int tick_sleep(unsigned long ticks)
{
    assert(!locked);
    sleeps += (unsigned int)ticks;
    pass_time((unsigned int)ticks * 10000u);
    return 0;
}

/* ---- the renderer's surface and the two ways out of it */
static unsigned int gpu_rows; /* that the last copy moved */
static unsigned int gpu_refuses, gpu_copies, gpu_calls, cpu_writes, invalidations, cleans, live_kept;
/* The processor's cache over each buffer: lines the GPU's pixels are newer than, and lines not written back yet. */
static unsigned int cache_older[2], cache_unwritten[2] = {1u, 1u};
static unsigned int texel_out(unsigned int word) { return live_kept ? word : word | 0xffu; }

static void check_target(const unsigned int *lines)
{
    unsigned int buffer = lines >= frame_buffers[1];
    assert(lines >= frame_buffers[0] && lines < frame_buffers[1] + WORDS);
    assert(!is_scanned(buffer));
}

int xpp_gl_pixmap_copy_frame(unsigned int *pixels, unsigned int keep_alpha,
                             const unsigned int (*bands)[2], unsigned int count)
{
    static const unsigned int whole[1][2] = {{0, HEIGHT}};
    unsigned int i, band, end = 0;
    if (!count) { bands = whole; count = 1; }
    for (band = 0; band < count; ++band) {               /* what stock's copy takes, in order and apart */
        assert(bands[band][0] % 8u == 0 && bands[band][1] % 8u == 0 && bands[band][1] >= 32u);
        assert(bands[band][0] >= end && bands[band][0] + bands[band][1] <= HEIGHT);
        end = bands[band][0] + bands[band][1];
    }
    ++gpu_calls;
    assert(locked);
    check_target(pixels);
    assert(!cache_unwritten[pixels == frame_buffers[1]]);
    cache_older[pixels == frame_buffers[1]] = 1;
    if (!keep_alpha)                                     /* the alpha pass, refused or not */
        for (band = 0; band < count; ++band)
            for (i = bands[band][0] * STRIDE; i < (bands[band][0] + bands[band][1]) * STRIDE; ++i)
                xpp_gl_surface[i] |= 0xffu;
    if (gpu_refuses) {
        for (i = 0; i < WORDS / 3u; ++i) pixels[i] = 0xdeadbeefu; /* a part of something */
        return 0;
    }
    for (gpu_rows = band = 0; band < count; ++band) {
        memcpy(pixels + bands[band][0] * STRIDE, xpp_gl_surface + bands[band][0] * STRIDE, bands[band][1] * STRIDE * 4u);
        gpu_rows += bands[band][1];
    }
    ++gpu_copies;
    pass_time(7000u * gpu_rows / HEIGHT);
    return 1;
}

void xpp_gl_lazy_backing_clear(void) { recorded = 0; }
void xpp_gl_lazy_backing_keep_alpha(unsigned int keep) { live_kept = keep; }
int xpp_gl_lazy_backing_recorded(void) { return (int)recorded; }
void xpp_gl_lazy_backing_row(unsigned int row, unsigned int *line)
{
    unsigned int x;
    for (x = 0; x < WIDTH; ++x) line[x] = texel_out(xpp_gl_surface[row * STRIDE + x]);
}
void xpp_gl_lazy_backing_band(unsigned int band, unsigned int *lines, unsigned int stride, unsigned int x0, unsigned int x1)
{
    unsigned int x, y;
    ++cpu_writes;
    check_target(lines);
    assert(!cache_older[lines >= frame_buffers[1]]);
    cache_unwritten[lines >= frame_buffers[1]] = 1;
    for (y = 0; y < XP4_BAND_ROWS; ++y)
        for (x = x0; x < x1; ++x) lines[y * stride + x] = texel_out(xpp_gl_surface[(band * XP4_BAND_ROWS + y) * STRIDE + x]);
}
/* A partial paint cleans its own rows only; the model takes any clean for all of them. */
void xpp_cache_clean_va(const void *storage, unsigned int bytes)
{
    assert(storage && bytes);
    if (bytes == WORDS * 4u) ++cleans;
    cache_unwritten[(const unsigned int *)storage >= frame_buffers[1]] = 0;
}
void xpp_cache_invalidate_va(const void *storage, unsigned int bytes)
{
    const unsigned int buffer = (const unsigned int *)storage >= frame_buffers[1];
    assert(storage && bytes == WORDS * 4u);
    assert(!cache_unwritten[buffer]);                    /* nothing the processor wrote is dropped */
    cache_older[buffer] = 0;
    ++invalidations;
}
/* The painted path copies the front buffer: it must not read lines older than the GPU's pixels. */
static void *copied_buffer(void *to, const void *from, size_t bytes)
{
    assert(!cache_older[(unsigned int *)to >= frame_buffers[1]]);
    assert(!cache_older[(const unsigned int *)from >= frame_buffers[1]]);
    cache_unwritten[(unsigned int *)to >= frame_buffers[1]] = 1;
    return memcpy(to, from, bytes);
}

/* ---- one frame, in the order of xpp-gl/xp4/gl.c: draw, the scanout's turn, publish, commit, redraw request */
static unsigned int random_state = 1;
static unsigned int random_below(unsigned int limit)
{
    random_state = random_state * 1664525u + 1013904223u;
    return (random_state >> 8) % limit;
}

static void draw(unsigned int left, unsigned int top, unsigned int right, unsigned int bottom)
{
    /* The layout is 720x480, the surface 900x600: 5 to 4. */
    unsigned int x, y, color = random_below(0xffffffu) << 8;
    for (y = top * 5u / 4u; y < (bottom * 5u + 3u) / 4u; ++y)
        for (x = left * 5u / 4u; x < (right * 5u + 3u) / 4u; ++x)
            xpp_gl_surface[y * STRIDE + x] = (color + ((x * 7u + y * 13u) << 8)) | random_below(256u);
}

static void check_shown(void)
{
    unsigned int buffer = given - 0x1000u, x, y;
    assert(buffer < 2u && buffer == xt4_focal_front);
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x)
            assert(frame_buffers[buffer][y * STRIDE + x] == texel_out(xpp_gl_surface[y * STRIDE + x]));
}

static unsigned int draw_time = 4000;                    /* at most, in microseconds */
static unsigned int draw_small;                          /* rectangles within one band's height */

/* A frame that changes one rectangle of the layout; whole: every pixel, as a new page does. */
static void frame(int whole)
{
    unsigned int left = 0, top = 0, right = 720, bottom = 480;
    if (!whole) {
        left = random_below(700);
        right = left + 1u + random_below(720u - left);
        top = random_below(470);
        bottom = top + 1u + random_below(draw_small ? 5u : 480u - top);
    }
    draw(left, top, right, bottom);
    pass_time(random_below(draw_time));
    xpp_osd_publish_scanout_note_rows(top, bottom);
    xpp_osd_publish_scanout_note_columns(left, right);
    xpp_osd_publish_scanout_render();
    /* begin_stock_opaque, the copy (which records the backing), the damage, commit */
    if (xpp_osd_publish_live_image != xpp_osd_publish_live_frame) {
        xpp_osd_publish_scanout_note_rows(0, 480);
        xpp_osd_publish_scanout_note_columns(0, 720);
    }
    xpp_osd_publish_live_frame = xpp_osd_publish_live_image;
    xpp_gl_lazy_backing_keep_alpha(xpp_osd_publish_live_image);
    recorded = 1;
    xpp_osd_publish_scanout_note_rows(top, bottom);
    xpp_osd_publish_scanout_note_columns(left, right);
    xpp_osd_publish_lazy = 1;
    published = ++sequence_counter;
    xpp_osd_publish_commit_frame(published);
    (void)xpp_osd_publish_request_redraw();
}

static void wait_shown(void)
{
    unsigned int before = reports, i;
    for (i = 0; i < 4u && reports == before; ++i) pass_time(REFRESH_US);
    assert(reports > before);
    check_shown();
}

static void open_page(void)
{
    xpp_osd_publish_force_opaque = 1;
    xpp_osd_publish_scanout_activate(1);
    xpp_osd_publish_scanout_invalidate();
    xpp_osd_publish_active_record = 1;
    pass_time(REFRESH_US);
}

static void close_page(void)
{
    xpp_osd_publish_force_opaque = xpp_osd_publish_live_image = 0;
    recorded = 0;
    xpp_osd_publish_scanout_activate(0);
    xpp_osd_publish_scanout_invalidate();
    xpp_osd_publish_active_record = 0;
    published = 0;
    xpp_osd_publish_lazy = 0;
}

static void test_copies(void)
{
    unsigned int before, i;
    open_page();
    before = passes;
    assert(!before && reports);                          /* nothing to show yet: the refresh reports, no stock pass */
    frame(1);                                            /* the first frame of a page is the GPU's too */
    assert(gpu_copies == 1 && cpu_writes == 0 && passes == before);
    wait_shown();
    for (i = 0; i < 3; ++i) { frame(0); wait_shown(); }
    assert(gpu_copies == 4 && cpu_writes == 0);
    /* The GPU is not asked (the lock is taken): the CPU copies the bands the buffer behind lacks,
     * those of the GPU's last frame too, and no others. */
    draw_small = 1;
    frame(0); wait_shown();
    lock_taken = 1; frame(0); wait_shown();
    assert(gpu_copies == 5 && cpu_writes > 0 && cpu_writes <= 4u);
    /* The GPU refuses, with a part written: the CPU starts from the buffer in front. */
    gpu_refuses = 1;
    cpu_writes = 0; frame(0); wait_shown();
    assert(cpu_writes > 0 && cpu_writes <= 4u);
    draw_small = 0;
    for (i = 0; i < 3; ++i) { frame(0); wait_shown(); }
    assert(gpu_copies == 5);
    gpu_refuses = 0;
    frame(0); wait_shown();
    assert(gpu_copies == 6);
    /* One frame of the CPU between two of the GPU. */
    gpu_refuses = 1; frame(0); wait_shown(); gpu_refuses = 0; frame(0); wait_shown();
    assert(gpu_copies == 7);
    /* A page over the live image keeps its alpha; the page after it is solid again. */
    before = gpu_calls;
    xpp_osd_publish_live_image = 1;
    frame(1); wait_shown(); frame(0); wait_shown(); frame(0); wait_shown();
    assert(gpu_calls == before + 3u);
    gpu_refuses = 1; frame(0); wait_shown(); gpu_refuses = 0; frame(0); wait_shown();
    assert(gpu_calls == before + 5u);
    xpp_osd_publish_live_image = 0;
    frame(1); wait_shown(); frame(0); wait_shown();
    assert(gpu_calls == before + 7u);
    /* Closed and opened again, at once and after the closing hold: nothing is taken from before. */
    for (i = 0; i < 2; ++i) {
        close_page();
        memset(frame_buffers[xt4_focal_front ^ 1u], 0x5a, sizeof frame_buffers[0]);
        if (i) {
            pass_time(10u * REFRESH_US);
            assert(given == 0);
            memset(frame_buffers, 0x5a, sizeof frame_buffers);   /* stock used the memory */
        }
        gpu_refuses = !i;
        open_page();
        frame(1); wait_shown(); frame(0); wait_shown();
        gpu_refuses = 0;
        frame(0); wait_shown();
    }
    close_page();
    pass_time(10u * REFRESH_US);
}

/* After XT4_REFUSALS_MAX refusals in a row the GPU is asked again only by the next page. */
static void test_refusals(void)
{
    unsigned int i, before;
    open_page();
    frame(1); wait_shown();
    gpu_refuses = 1;
    before = gpu_calls;
    for (i = 0; i < XT4_REFUSALS_MAX + 4u; ++i) { frame(0); wait_shown(); }
    assert(gpu_calls == before + XT4_REFUSALS_MAX);
    gpu_refuses = 0;
    frame(0); wait_shown();
    assert(gpu_calls == before + XT4_REFUSALS_MAX);
    close_page();
    open_page();
    frame(1); wait_shown();
    assert(gpu_calls == before + XT4_REFUSALS_MAX + 1u);
    close_page();
    pass_time(10u * REFRESH_US);
}

/* A frame that starts too early (a stock pass released it) waits for the controller, a bounded time. */
static void test_early_frames(void)
{
    unsigned int before, i;
    open_page();
    frame(1); wait_shown();
    pass_time(2000);
    frame(0);
    before = sleeps;
    frame(0);                    /* the one before is in no controller yet: check_target would assert */
    assert(sleeps > before && sleeps <= before + XT4_LEAVE_TICKS);
    wait_shown();
    /* The display stops: nothing scans, nothing waits, and the promised report is overdue. */
    frame(0);
    display_on = 0;
    before = reports;
    pass_time(100000);
    assert(!xpp_osd_publish_scanout_report_overdue() && reports == before);
    pass_time(100000);
    assert(xpp_osd_publish_scanout_report_overdue() && !xpp_osd_publish_scanout_report_overdue());
    before = passes;
    assert(xpp_osd_publish_request_redraw() == XPP_OSD_PUBLISH_OK && passes == before + 1u);
    before = sleeps;
    frame(0);
    assert(sleeps == before && passes > 0);
    display_on = 1;
    next_programming = now_us + 1000u;
    pass_time(2u * REFRESH_US);
    check_shown();
    /* The viewfinder keeps the stock pass: the report is the commit's, and a pass is requested. */
    viewfinder = 1;
    for (i = 0; i < 2; ++i) {                            /* also right after the switch */
        pass_time(i ? 4u * REFRESH_US : REFRESH_US);
        before = passes;
        frame(0);
        assert(passes == before + 1u);
    }
    pass_time(2u * REFRESH_US);
    check_shown();
    viewfinder = 0;
    pass_time(5u * REFRESH_US);
    before = passes;
    frame(0); wait_shown();
    assert(passes == before);
    /* A frame that changed nothing asks for a redraw only: the next refresh reports. */
    assert(xpp_osd_publish_request_redraw() == XPP_OSD_PUBLISH_OK && passes == before);
    wait_shown();
    close_page();
    pass_time(10u * REFRESH_US);
}

/* A page opens: the refreshes report before its first frame, so stock is asked for a pass only while no screen runs. */
/* The painter keeps off the surfaces of the two screens, as long as the frame buffers are ours. */
static void test_painter_kept_off(void)
{
    assert(xpp_osd_publish_scanout_takes(900u, 600u) && xpp_osd_publish_scanout_takes(1280u, 960u));
    assert(!xpp_osd_publish_scanout_takes(720u, 480u));
    window_ours = 0;
    assert(!xpp_osd_publish_scanout_takes(900u, 600u));
    window_ours = 1;
}

static void test_opening(void)
{
    unsigned int before;
    pass_time(10u * REFRESH_US);
    xpp_osd_publish_scanout_activate(1);
    xpp_osd_publish_active_record = 1;
    before = passes;
    assert(xpp_osd_publish_request_redraw() == XPP_OSD_PUBLISH_OK && passes == before);
    before = reports;
    pass_time(2u * REFRESH_US);
    assert(reports > before);
    before = passes;
    assert(xpp_osd_publish_request_redraw() == XPP_OSD_PUBLISH_OK && passes == before);
    display_on = 0;
    pass_time(100000);
    assert(xpp_osd_publish_request_redraw() == XPP_OSD_PUBLISH_OK && passes == before + 1u);
    display_on = 1;
    next_programming = now_us + 1000u;
    close_page();
    before = passes;
    assert(xpp_osd_publish_request_redraw() == XPP_OSD_PUBLISH_OK && passes == before + 1u); /* closed: stock's own */
    pass_time(10u * REFRESH_US);
}

/* The dial goes to panorama with the page open and back: the window was stock's memory meanwhile. */
static void test_window_lost(void)
{
    unsigned int before;
    open_page();
    frame(1); wait_shown(); frame(0); wait_shown();
    pass_time((unsigned int)(next_programming - now_us) + 2000u);
    window_ours = 0;
    before = gpu_calls;
    frame(0);                                            /* before the display knows */
    assert(gpu_calls == before);
    pass_time(3u * REFRESH_US);
    assert(given == 0);
    frame(0);                                            /* drawn, and written nowhere */
    assert(gpu_calls == before);
    memset(frame_buffers, 0x77, sizeof frame_buffers);
    ++window_given;                                      /* stock wrote it, some of it still in the cache */
    cache_unwritten[0] = cache_unwritten[1] = 1;
    pass_time(3u * REFRESH_US);
    window_ours = 1;
    pass_time(3u * REFRESH_US);
    check_shown();
    frame(0); wait_shown();
    close_page();
    pass_time(10u * REFRESH_US);
}

/* The clock's low readings, at every phase of tick and refresh: frames that start at once still find
 * the buffer behind left alone. */
static void test_clock(void)
{
    unsigned int i;
    open_page();
    frame(1); wait_shown();
    draw_small = 1;
    for (i = 0; i < 400; ++i) {
        pass_time((unsigned int)(next_programming - now_us) + random_below(300)); /* just programmed */
        frame(0);
    }
    /* A right reading that ends in 0, on a display that starts again: taken as the later time. */
    display_on = 0;
    pass_time(200000);
    frame(0);
    next_programming = (now_us / 10000u + 2u) * 10000u + 500u;
    display_on = 1;
    pass_time((unsigned int)(next_programming - now_us));
    draw_time = 1;
    frame(0);
    draw_time = 4000;
    wait_shown();
    draw_small = 0;
    assert(low_readings > 10);
    close_page();
    pass_time(10u * REFRESH_US);
}

static void test_random(void)
{
    unsigned int step, open = 0;
    for (step = 0; step < 1500; ++step) {
        unsigned int what = random_below(40);
        if (!open) { open_page(); open = 1; frame(1); wait_shown(); continue; }
        if (what == 0) { close_page(); open = 0; pass_time(random_below(12u * REFRESH_US)); continue; }
        if (what < 4 && xpp_osd_publish_live_image != (what & 1u)) {
            xpp_osd_publish_live_image = what & 1u;
            frame(1); wait_shown();
            continue;
        }
        gpu_refuses = what > 30;
        lock_taken = what > 20 && what < 25;
        frame(0);
        if (what & 1u) wait_shown();                     /* otherwise the next frame comes early */
        else pass_time(random_below(2000));
    }
    if (open) { pass_time(3u * REFRESH_US); check_shown(); close_page(); }
}

/* Frames the GPU copies ask for no cache work once both buffers are the GPU's. */
/* A frame that changes a few rows moves those and the ones of the frame before, not the whole frame. */
static void test_rows(void)
{
    unsigned int i, copied;
    open_page();
    frame(1); wait_shown();
    assert(gpu_rows == HEIGHT);
    frame(1); wait_shown();
    draw_small = 1;
    copied = gpu_copies;
    for (i = 0; i < 40u; ++i) {
        frame(0); wait_shown();
        assert(i == 0 || (gpu_rows >= 32u && gpu_rows <= 80u));
    }
    assert(gpu_copies == copied + 40u);
    ++window_given;                                      /* stock had the memory: a whole frame, twice */
    cache_unwritten[0] = cache_unwritten[1] = 1;
    frame(0); wait_shown(); assert(gpu_rows == HEIGHT);
    frame(0); wait_shown(); assert(gpu_rows == HEIGHT);
    frame(0); wait_shown(); assert(gpu_rows <= 80u);
    draw_small = 0;
    close_page();
}

static void test_cache_work(void)
{
    unsigned int i, before, copied;
    open_page();
    for (i = 0; i < 4u; ++i) { frame(1); wait_shown(); }
    before = cleans + invalidations;
    copied = gpu_copies;
    for (i = 0; i < 50u; ++i) { frame(i & 1u); wait_shown(); }
    assert(gpu_copies == copied + 50u && cleans + invalidations == before);
    close_page();
}

int main(void)
{
    test_copies();
    test_refusals();
    test_early_frames();
    test_opening();
    test_painter_kept_off();
    test_window_lost();
    test_clock();
    test_random();
    test_cache_work();
    test_rows();
    printf("scanout: ok, %u GPU copies of %u asked for, %u bands by the CPU, %u ticks waited\n",
           gpu_copies, gpu_calls, cpu_writes, sleeps);
    return 0;
}
