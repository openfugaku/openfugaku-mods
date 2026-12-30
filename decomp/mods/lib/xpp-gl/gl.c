#ifdef XPP_OSD_PUBLISH_CRUMBS
#include "xt20_crumbs.h"
#define FM_GL_CRUMB(site, left) xt20_crumb(site, left)
#else
#define FM_GL_CRUMB(site, left) ((void)0)
#endif
#include "fm_gl_display.h"
#include "xpp_gl_session.h"
#include "xpp_osd_publish.h"
#include "xpp_gl.h"
#include "window.h"
#include "vglib.h"
#include "x70_gles.h"
#include "api.h"
#include "x70mod.h"
#include "../spare-memory/include/x70_spare_memory.h"
#include "fm_xpp_graphics_lease.h"
#include "fm_task_stack.h"
#include "x70_lifetime.h"
#include "fm_allocators.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef XPP_GL_LCD_WIDTH
#error "The XPP GL target must supply scanout and backing geometry"
#endif
#define FM_RENDER_WIDTH XPP_GL_LCD_WIDTH
#define FM_RENDER_HEIGHT XPP_GL_LCD_HEIGHT
#define FM_BACKING_WIDTH XPP_GL_BACKING_WIDTH
#define FM_BACKING_HEIGHT XPP_GL_BACKING_HEIGHT
#ifndef XPP_GL_EVF_DOUBLE_BUFFER
#define XPP_GL_EVF_DOUBLE_BUFFER 0
#endif
#if XPP_GL_EVF_DOUBLE_BUFFER
#include "fm_caches.h"
#include "scanout.h"
#endif
#ifndef XPP_GL_EVF_SKIP_OPAQUE_RESOLVE
#define XPP_GL_EVF_SKIP_OPAQUE_RESOLVE 1
#endif
#define FM_EVF_BANDS (XPP_GL_EVF_DOUBLE_BUFFER ? 3u : 2u)
#define FM_EVF_PAGE_WIDTH XPP_GL_EVF_PAGE_WIDTH
#define FM_EVF_PAGE_HEIGHT XPP_GL_EVF_PAGE_HEIGHT
#define FM_EVF_BAND_HEIGHT (XPP_GL_EVF_DOUBLE_BUFFER ? FM_EVF_PAGE_HEIGHT / FM_EVF_BANDS : XPP_GL_EVF_BAND_HEIGHT)
#define FM_EVF_VIEWPORT_HEIGHT (XPP_GL_EVF_DOUBLE_BUFFER ? FM_EVF_BAND_HEIGHT : XPP_GL_EVF_BAND_VIEWPORT_HEIGHT)
#define FM_EVF_ROW_BYTES (FM_EVF_PAGE_WIDTH * 4u)
#define FM_EVF_BYTES (FM_EVF_PAGE_HEIGHT * FM_EVF_ROW_BYTES)
#define FM_FRAME_PERIOD_MS (XPP_GL_EVF_DOUBLE_BUFFER ? 17u : 33u)
#define FM_SCANOUT_BYTES (FM_BACKING_WIDTH * FM_RENDER_HEIGHT * 4u)
_Static_assert(FM_EVF_BYTES <= 2u * FM_SCANOUT_BYTES,
               "the EVF page must fit the LCD lease");
#define FM_PLAYBACK_BLANK_BYTES 64u
/* Copy tile height used by the scanout exporter. */
#define FM_BAND_ROWS XPP_GL_COPY_TILE_ROWS
_Static_assert(FM_EVF_BAND_HEIGHT % FM_BAND_ROWS == 0, "EVF export must use whole tile rows");
_Static_assert(FM_EVF_BANDS * FM_EVF_BAND_HEIGHT == FM_EVF_PAGE_HEIGHT,
               "EVF bands must cover the full image");
#define FM_ALL_BANDS ((UINT64_C(1) << (FM_RENDER_HEIGHT / FM_BAND_ROWS)) - 1u)
/* The stock GL driver and the shared renderer nest deeply; the UI task's own
 * stack overflowed its kernel guard in the emulator. Session work runs on this
 * stack instead; its lowest words are a guard checked after every run. */
#define FM_STACK_BYTES 0x10000u
#define FM_STACK_GUARD_WORDS 8u
#define FM_STACK_GUARD 0xa5a5a5a5u

static struct xpp_gl_session FM_session;

void xpp_gl_render_viewport(unsigned short *width, unsigned short *height)
{
    /* Stock GLES uses the attachment extent for projection. The publisher
     * copies the lower-left LCD-sized region of that texture. */
    *width = FM_BACKING_WIDTH;
    *height = FM_session.height ? FM_session.height : FM_BACKING_HEIGHT;
}

unsigned int xpp_gl_session_stack[FM_STACK_BYTES / 4u] X70_DATA_REGION_ZERO(xpp_gl_session_stack)
    __attribute__((aligned(8)));
volatile unsigned int xpp_gl_stack_overflow_record;
static struct FM_GLView FM_view;
struct FM_GLStats xpp_gl_stats_record;
volatile enum FM_GLDisplayState xpp_gl_state_record = FM_GL_CLOSED;
volatile unsigned int xpp_gl_ack_count_record;
volatile unsigned int xpp_gl_ack_sequence_record;
volatile unsigned int xpp_gl_open_count_record;
volatile unsigned int xpp_gl_show_count_record;
volatile unsigned int xpp_gl_hide_count_record;
volatile unsigned int xpp_gl_close_count_record;
#define FM_stats xpp_gl_stats_record
#define FM_state xpp_gl_state_record
static struct FM_GLDisplay *FM_active_display;

static void FM_set_state(enum FM_GLDisplayState state)
{
    if (FM_active_display) FM_active_display->session_state = state;
    __atomic_store_n(&FM_state, state, __ATOMIC_RELEASE);
}
static volatile unsigned int FM_hidden = 1;
static unsigned int FM_want_visible;
static unsigned int FM_present_requested;
/* The panel the stock frame last programmed, from window.c's output extent. */
static unsigned int FM_panel;
/* The panel the presentation loop last saw (the render sets FM_panel itself,
 * so change detection needs its own record). */
static unsigned int FM_last_panel;
static int FM_lcd_backing_valid;
static int FM_evf_repaint;
static unsigned int FM_retirement_requested;
extern volatile unsigned char ui_mode;
enum { FM_GL_MODE_PLAY = XPP_UI_MODE_PLAY, FM_EGL_SEMAPHORE = XPP_GL_EGL_SEMAPHORE };
static volatile unsigned int FM_released = 1;
static volatile unsigned int FM_requested;
static volatile unsigned int FM_output_pending;
static volatile unsigned int FM_deferred;
static volatile unsigned int FM_continuous;
static volatile unsigned int FM_uncapped;
static volatile unsigned int FM_output_mode;
static volatile unsigned int FM_output_sequence;
static volatile unsigned int FM_output_calls;
static volatile unsigned int FM_output_copy_count;
static volatile unsigned int FM_ack_sequence;
static xpp_osd_publish_output_observer FM_output_observer;
static unsigned int FM_publisher_observer_installed;
static void *FM_scanout_lease;
#if XPP_GL_EVF_DOUBLE_BUFFER
static unsigned int FM_scanout_back;
static int FM_scanout_fits_evf;
static int FM_scanout_single_evf;
static unsigned int FM_evf_lease_retries;
static unsigned char FM_evf_single_blank[FM_PLAYBACK_BLANK_BYTES] __attribute__((aligned(64)));
static struct FM_GLBandRows FM_evf_missed[2][FM_EVF_BANDS];
#endif
/* The graphics pool epoch the lease came from: a later reset makes it stock's
 * memory again (FM_XppGraphics_poolEpoch). */
static unsigned int FM_scanout_epoch;
static unsigned int FM_scanout_pool_reset;
static uint64_t FM_missing_rows[2];
static unsigned int FM_resolve_retained;
static int FM_retained_opaque;
static int FM_backing_rendered;
static unsigned int FM_export_pending;
/* A frame was ready but the window was away: the page has to be hidden rather
 * than stay open and invisible over stock's scene. */
static unsigned int FM_export_lost;
static unsigned int FM_window_output_pending;
static unsigned int FM_window_output_address;
static unsigned int FM_window_release_pending;
/* When the release began, and how many seconds of waiting it has acted on. */
static unsigned int FM_release_since_ms, FM_release_asked;
volatile unsigned int xpp_gl_window_bands_record;
volatile unsigned int xpp_gl_evf_draw_bands_record, xpp_gl_evf_draw_rows_record;
volatile unsigned int xpp_gl_evf_export_bands_record, xpp_gl_evf_export_rows_record;
/* PBQ P2 (diagnostic): where an EVF export's time goes, in ms summed over
 * exports: 0 the page's draw, 1 band draws with their GPU finish, 2 backing
 * and alpha resolve, 3 the copy and the opacity pass. */
volatile unsigned int xpp_gl_window_frames_record;
/* Picker timing for the read-only ff80 poll: the last and longest alpha
 * resolve, the last and longest frame (render start to export queued), and
 * the frames and duration of the last step. A step is a run of exported
 * frames whose idle gap stays within FM_STEP_GAP_MS plus the previous
 * frame's duration; the step record keeps the last run after the keys are
 * released. */
volatile unsigned int xpp_gl_resolve_ms_record, xpp_gl_resolve_max_ms_record;
volatile unsigned int xpp_gl_frame_ms_record, xpp_gl_frame_max_ms_record;
volatile unsigned int xpp_gl_step_frames_record, xpp_gl_step_ms_record;
enum { FM_STEP_GAP_MS = 400 };
static unsigned int FM_frame_started_ms;
static unsigned int FM_last_frame_ms;
static unsigned int FM_last_frame_duration_ms;
static unsigned int FM_step_started_ms;
/* Per-frame stage stamps (ms) for FM_stats: render start, prepared, drawn
 * (scene submitted), finished (GPU done), exported. Stages a frame skips
 * take the previous stamp, so their time counts as 0. */
enum { FM_STAMP_START, FM_STAMP_PREPARED, FM_STAMP_DRAWN, FM_STAMP_FINISHED, FM_STAMPS };
static unsigned int FM_stamp[FM_STAMPS], FM_stamp_set;
static struct {
    unsigned int started_ms, frames, flips, total_ms, stage_ms[FM_STAMPS];
} FM_second;
static unsigned int FM_step_frames;
/* Lease attempts that failed, why the last one failed (FM_XPP_WINDOW_* bits,
 * or FM_LEASE_NO_MEMORY when the window was available) and the controller
 * registers it saw. */
volatile unsigned int xpp_gl_lease_failures_record;
volatile unsigned int xpp_gl_lease_reason_record;
volatile unsigned int xpp_gl_artwork_wait_record;
volatile unsigned int xpp_gl_page_due_record;
volatile struct FM_XppWindowRegisters xpp_gl_lease_registers_record;
enum { FM_LEASE_NO_MEMORY = 1u << 8, FM_DRAW_SPARE = 640u * 1024u };

static unsigned int FM_now_ms(void)
{
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    return (unsigned int)milliseconds;
}

static void FM_stamp_at(unsigned int stage)
{
    FM_stamp[stage] = FM_now_ms();
    FM_stamp_set |= 1u << stage;
}

/* Publish the last second's frame statistics into FM_stats (the struct every
 * GL display fills: fps, shown_fps, total_ms, the four stage means in tenths
 * of a ms). Called at each export and each output boundary, so an idle second
 * publishes zeros instead of keeping the last busy second's figures. Stages:
 * bind_t = prepare (layout, damage), submit_t = scene draw calls,
 * draw_t = GPU finish, restore_t = export (resolve, window queue). */
static void FM_second_roll(unsigned int now)
{
    if (!FM_second.started_ms) FM_second.started_ms = now;
    if (now - FM_second.started_ms < 1000u) return;
    {
        const unsigned int frames = FM_second.frames;
        unsigned int *means[4] = {&FM_stats.bind_t, &FM_stats.submit_t, &FM_stats.draw_t,
                                  &FM_stats.restore_t};
        FM_stats.fps = frames;
        FM_stats.shown_fps = FM_second.flips;
        FM_stats.total_ms = frames ? FM_second.total_ms / frames : 0u;
        for (unsigned int i = 0; i < 4u; ++i)
            *means[i] = frames ? FM_second.stage_ms[i] * 10u / frames : 0u;
    }
    FM_second.frames = FM_second.flips = FM_second.total_ms = 0;
    for (unsigned int i = 0; i < FM_STAMPS; ++i) FM_second.stage_ms[i] = 0;
    FM_second.started_ms = now;
}

/* One frame reached the export queue at `now`: add its stage times. */
static void FM_count_frame(unsigned int now)
{
    unsigned int previous = FM_stamp[FM_STAMP_START];
    for (unsigned int i = 1; i <= FM_STAMPS; ++i) {
        const unsigned int at = i == FM_STAMPS ? now :
            (FM_stamp_set & (1u << i)) ? FM_stamp[i] : previous;
        FM_second.stage_ms[i - 1u] += at - previous;
        previous = at;
    }
    FM_second.total_ms += now - FM_stamp[FM_STAMP_START];
    ++FM_second.frames;
    FM_stamp_set = 0;
    FM_second_roll(now);
}

/* One alpha resolve with its duration recorded for the ff80 poll. */
static void FM_resolve_timed(const struct xpp_gl_backing *backing, unsigned int view_height,
    unsigned int left, unsigned int top, unsigned int right, unsigned int bottom)
{
    const unsigned int started = FM_now_ms();
    FM_xpp_resolve_alpha(backing, view_height, left, top, right, bottom);
    const unsigned int elapsed = FM_now_ms() - started;
    xpp_gl_resolve_ms_record = elapsed;
    if (elapsed > xpp_gl_resolve_max_ms_record)
        xpp_gl_resolve_max_ms_record = elapsed;
}

/* One frame reached its export queue: record the frame duration from the
 * render start and update the current step's frame count and duration. A
 * step continues while the idle gap stays within FM_STEP_GAP_MS of the
 * previous frame's own duration, so a slow panel does not split its step. */
/* A page provider's companion presentation: VGLIB calls it right after a
 * page frame was queued to the window, so a display change the provider
 * holds back (the playback page's picture plane) is sent with the overlay
 * frame that shows the same state, not one overlay render earlier. */
extern void FM_XppGL_frameQueued(void) __attribute__((weak));
/* Optional, for the provider's timing: a page frame's render starts (UI task),
 * and the display took a queued one (the output task, after the frame end). */
extern void FM_XppGL_frameStarted(void) __attribute__((weak));
extern void FM_XppGL_frameLatched(void) __attribute__((weak));

static void FM_frame_exported(void)
{
    const unsigned int now = FM_now_ms();
    const unsigned int elapsed = now - FM_frame_started_ms;
    xpp_gl_frame_ms_record = elapsed;
    FM_count_frame(now);
    if (elapsed > xpp_gl_frame_max_ms_record)
        xpp_gl_frame_max_ms_record = elapsed;
    if (!FM_last_frame_ms ||
        now - FM_last_frame_ms > FM_STEP_GAP_MS + FM_last_frame_duration_ms) {
        FM_step_started_ms = now;
        FM_step_frames = 1;
    } else {
        ++FM_step_frames;
    }
    FM_last_frame_ms = now;
    FM_last_frame_duration_ms = elapsed;
    xpp_gl_step_frames_record = FM_step_frames;
    xpp_gl_step_ms_record = now - FM_step_started_ms;
    if (FM_XppGL_frameQueued) FM_XppGL_frameQueued();
}

static int FM_sequence_reached(unsigned int current, unsigned int requested)
{
    return requested && (int)(current - requested) >= 0;
}

/* The session's GL and EGL errors are copied here: closing after the failure
 * clears the session, and the stats record stays until the next open. */
static void FM_memory_clear(void);
static __attribute__((noinline)) void FM_fail(int error)
{
    FM_stats.error = error;
    FM_stats.gl_error = FM_session.gl_error;
    FM_stats.egl_error = FM_session.egl_error;
    FM_set_state(FM_GL_FAILED);
    FM_requested = 0;
    FM_memory_clear();
    if (FM_scanout_lease) FM_xpp_window_hide();
    /* The view closes now, not at the next key: until it does, the scanout
     * and backing stay taken from the pool stock's own screen draws from. */
    if (FM_view.display_failed) FM_view.display_failed(FM_view.context);
}

/* One session operation on the private stack: run a callback in the session,
 * create the session, or destroy it. */
enum FM_StackOp { FM_OP_RUN, FM_OP_CREATE, FM_OP_DESTROY };
struct FM_StackRun {
    enum FM_StackOp op;
    int (*function)(void *);
    void *context;
    int result;
};

static void FM_stack_run(void *opaque)
{
    struct FM_StackRun *run = opaque;
    if (run->op == FM_OP_CREATE)
        run->result = xpp_gl_session_create(&FM_session, FM_BACKING_WIDTH,
            XPP_GL_EVF_DOUBLE_BUFFER && FM_panel == FM_XPP_PANEL_EVF ?
                FM_EVF_BAND_HEIGHT : FM_BACKING_HEIGHT);
    else if (run->op == FM_OP_DESTROY)
        run->result = xpp_gl_session_destroy(&FM_session);
    else
        run->result = xpp_gl_session_run(&FM_session, run->function, run->context);
}

/* The stock VGLIB job that already holds EGL may be waiting for a native
 * VGLIB request. Never wait for that owner from the VGLIB receive loop. */
extern int graphics_semaphore_take(unsigned int semaphore, int wait);
extern int vglib_egl_unlock(void);

static int FM_take_egl(void)
{
    return graphics_semaphore_take(FM_EGL_SEMAPHORE, 0) == 0;
}

/* VGLIB owns the private stack and has acquired the stock EGL lock. */
static int FM_session_op(enum FM_StackOp op, int (*function)(void *), void *context)
{
    struct FM_StackRun run = {op, function, context, 0};
    unsigned int i;
    for (i = 0; i < FM_STACK_GUARD_WORDS; ++i) xpp_gl_session_stack[i] = FM_STACK_GUARD;
    FM_Tasks_callOnStack(xpp_gl_session_stack + FM_STACK_BYTES / 4u, FM_stack_run, &run);
    for (i = 0; i < FM_STACK_GUARD_WORDS; ++i) {
        if (xpp_gl_session_stack[i] != FM_STACK_GUARD) {
            xpp_gl_stack_overflow_record = 1;
            return XPP_GL_SESSION_STATE;
        }
    }
    return run.result;
}

static int FM_session_run(int (*function)(void *), void *context)
{
    return FM_session_op(FM_OP_RUN, function, context);
}

static int FM_vglib_job(void);
static void FM_hide_now(void);

static int FM_post_work(void)
{
    const unsigned int mode = ui_mode;
    if (!FM_xpp_window_mode_allows_lease(mode) &&
        (mode != FM_GL_MODE_PLAY ||
         (FM_state == FM_GL_CLOSED && !__atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE))))
        return XPP_GL_SESSION_STATE;
    return FM_XppVglib_post(FM_vglib_job);
}

static void FM_schedule_frame(void)
{
    if (FM_state == FM_GL_RUNNING && !FM_deferred) (void)FM_post_work();
}

static void FM_window_output__crumbed(unsigned int address)
{
    __atomic_store_n(&FM_window_output_address, address, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_window_output_pending, 1u, __ATOMIC_RELEASE);
    (void)FM_post_work();
}
static void FM_window_output(unsigned int address)
{
    FM_GL_CRUMB(13u, 0u); FM_window_output__crumbed(address); FM_GL_CRUMB(13u, 1u);
}


/* The pool that held the scanout lease was reset since the lease: the memory
 * belongs to stock again and must never be released. Forget the lease so the
 * page can close and a later open takes a buffer from the new pool. */
static void FM_forget_scanout_lease(void)
{
#if XPP_GL_EVF_DOUBLE_BUFFER
    FM_scanout_back = 0;
    FM_scanout_single_evf = 0;
#endif
    __atomic_store_n(&FM_scanout_lease, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_scanout_pool_reset, 0u, __ATOMIC_RELEASE);
    FM_window_release_pending = 0;
    FM_export_pending = 0;
    FM_hidden = 1;
    if (FM_active_display) FM_active_display->gl_visible = 0;
    FM_xpp_window_released();
    FM_stats.buffers = 1;
    if (FM_state == FM_GL_CLOSED) {
        FM_released = 1;
        if (FM_active_display) FM_active_display->released = 1;
    }
}

/* Mirror the glyph-lease pool-epoch rule: a reset reported while the scanout
 * lease was held retires that lease with the pool, so the latch must not keep
 * FM_window_release from finishing the close. */
static void FM_scanout_epoch_check(void)
{
    if (__atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&FM_scanout_pool_reset, __ATOMIC_ACQUIRE) &&
        FM_scanout_epoch != FM_XppGraphics_poolEpoch())
        FM_forget_scanout_lease();
}

static void FM_window_release(void)
{
    FM_scanout_epoch_check();
    if (!FM_window_release_pending ||
        __atomic_load_n(&FM_scanout_pool_reset, __ATOMIC_ACQUIRE) ||
        !FM_xpp_window_quiet()) return;
    if (
#if XPP_GL_EVF_DOUBLE_BUFFER
        !FM_scanout_single_evf &&
#endif
        FM_XppGraphics_releaseScanout(FM_scanout_lease, FM_scanout_epoch)) return;
#if XPP_GL_EVF_DOUBLE_BUFFER
    FM_scanout_back = 0;
    FM_scanout_single_evf = 0;
#endif
    __atomic_store_n(&FM_scanout_lease, 0, __ATOMIC_RELEASE);
    FM_window_release_pending = 0;
    FM_xpp_window_released();
    FM_stats.buffers = 1;
    if (FM_state == FM_GL_CLOSED) {
        FM_released = 1;
        if (FM_active_display) FM_active_display->released = 1;
    }
}

static void FM_publisher_output__crumbed(unsigned int mode, unsigned int sequence,
                                unsigned int output_calls, unsigned int copy_count)
{
    FM_output_mode = mode;
    FM_output_sequence = sequence;
    FM_output_calls = output_calls;
    FM_output_copy_count = copy_count;
    __sync_synchronize();
    __sync_lock_test_and_set(&FM_output_pending, 1);
    (void)FM_post_work();
}
static void FM_publisher_output(unsigned int mode, unsigned int sequence, unsigned int output_calls, unsigned int copy_count)
{
    FM_GL_CRUMB(14u, 0u); FM_publisher_output__crumbed(mode, sequence, output_calls, copy_count); FM_GL_CRUMB(14u, 1u);
}


#if XPP_GL_EVF_DOUBLE_BUFFER
static int FM_resize_backing(void *opaque)
{
    const unsigned int height = *(const unsigned int *)opaque;
    struct xpp_gl_backing backing;
    gles_bind_texture(0x0de1, FM_session.texture);
    gles_tex_image2d(0x0de1, 0, 0x1908, FM_BACKING_WIDTH, height, 0, 0x1908, 0x1401, 0);
    gles_framebuffer_texture2d(0x8d40, 0x8ce0, 0x0de1, FM_session.texture, 0);
    FM_session.framebuffer_status = gles_check_framebuffer_status(0x8d40);
    if (FM_session.framebuffer_status != 0x8cd5u) return XPP_GL_SESSION_FRAMEBUFFER;
    const unsigned int error = gles_get_current_error();
    if (error) { FM_session.gl_error = error; return XPP_GL_SESSION_GL; }
    FM_session.height = height;
    return xpp_gl_session_color_backing(&FM_session, &backing);
}

static void FM_band_miss(struct FM_GLBandRows *missed, struct FM_GLBandRows changed)
{
    if (!changed.bottom) return;
    if (!missed->bottom || changed.top < missed->top) missed->top = changed.top;
    if (changed.bottom > missed->bottom) missed->bottom = changed.bottom;
}
#endif


static int FM_create_context(void *opaque)
{
    struct xpp_gl_session *session = opaque;
    int result = FM_view.create ? FM_view.create(FM_view.context) : 0;
    if (result) return result;
    session->framebuffer_status = 0x8cd5u;
    return 0;
}

static int FM_destroy_context(void *opaque)
{
    (void)opaque;
    if (FM_view.destroy) FM_view.destroy(FM_view.context);
    return 0;
}

static uintptr_t FM_scanout_pixels(void)
{
#if XPP_GL_EVF_DOUBLE_BUFFER
    if (FM_scanout_single_evf) return FM_scanout_back;
#endif
    return (uintptr_t)FM_scanout_lease +
        (XPP_GL_EVF_DOUBLE_BUFFER ? FM_PLAYBACK_BLANK_BYTES : 0u);
}

struct FM_RenderCall {
    unsigned int now_ms;
    struct xpp_gl_backing backing;
    int prepared;
    int rendered;
};

/* Straight-alpha conversion of exactly the pixels a view listed as possibly
 * premultiplied, timed as one pass for the ff80 poll. */
static void FM_resolve_list(const struct xpp_gl_backing *backing,
                            const struct FM_GLDamage *damage)
{
    struct FM_GLResolve resolve;
    struct FM_Rect piece;
    const unsigned int started = FM_now_ms();
    for (FM_GLResolve_begin(&resolve, damage); FM_GLResolve_next(&resolve, &piece);)
        FM_xpp_resolve_alpha(backing, FM_RENDER_HEIGHT, (unsigned int)piece.left,
                             (unsigned int)piece.top, (unsigned int)piece.right,
                             (unsigned int)piece.bottom);
    const unsigned int elapsed = FM_now_ms() - started;
    xpp_gl_resolve_ms_record = elapsed;
    if (elapsed > xpp_gl_resolve_max_ms_record) xpp_gl_resolve_max_ms_record = elapsed;
}

static void FM_include_damage(const struct xpp_gl_backing *backing,
                              const struct FM_GLDamage *damage)
{
    const struct FM_Rect bounds = {damage->left, damage->top, damage->right, damage->bottom};
    const struct FM_Rect *rectangles = damage->count ? damage->rectangles : &bounds;
    const unsigned int count = damage->count ? damage->count : 1u;
    uint64_t bands = 0;
    unsigned int pixels = 0;
    /* A view that classified its batch names the damaged pixels that can
     * still hold premultiplied color; convert those instead of the damage. */
    const int listed = FM_view.premultiplied_alpha && !damage->opaque &&
        !FM_resolve_retained && damage->resolve_known;

    if (listed) FM_resolve_list(backing, damage);
    for (unsigned int index = 0; index < count && index < FM_GL_DAMAGE_RECTS; ++index) {
        const struct FM_Rect rect = rectangles[index];
        if (rect.left < 0 || rect.top < 0 || rect.left >= rect.right || rect.top >= rect.bottom ||
            rect.right > (int)FM_RENDER_WIDTH || rect.bottom > (int)FM_RENDER_HEIGHT) continue;
        if (FM_view.premultiplied_alpha && !damage->opaque && !FM_resolve_retained && !listed)
            FM_resolve_timed(backing, FM_RENDER_HEIGHT, rect.left, rect.top, rect.right, rect.bottom);
        const unsigned int top = (unsigned int)rect.top / FM_BAND_ROWS;
        const unsigned int bottom = ((unsigned int)rect.bottom + FM_BAND_ROWS - 1u) / FM_BAND_ROWS;
        bands |= ((UINT64_C(1) << bottom) - 1u) ^ ((UINT64_C(1) << top) - 1u);
        pixels += (unsigned int)(rect.right - rect.left) * (unsigned int)(rect.bottom - rect.top);
    }
    if (pixels) FM_retained_opaque = damage->opaque &&
        (FM_retained_opaque || pixels == FM_RENDER_WIDTH * FM_RENDER_HEIGHT);
    FM_missing_rows[0] |= bands;
    FM_missing_rows[1] |= bands;
    /* Queue a swap even on zero-damage frames (e.g. frame 0 of an off-screen
     * sheet presentation or spring animation) so the LCD boundary delivers
     * FM_view.presented and unblocks waiting presentation/motion clocks. */
    FM_export_pending = 1;
}

/* Overlay opacity uses the display window in REC. A changed percentage
 * queues the retained frame with the new window opacity. Only the software
 * fallback repaints scanout pixels to apply a new percentage. */
static unsigned int FM_page_percent = 100;

static void FM_page_opacity_sync(void)
{
    const unsigned int percent = FM_xpp_page_percent();
    if (percent == FM_page_percent) return;
    FM_page_percent = percent;
    if (!XPP_GL_HARDWARE_MENU_OPACITY) {
        FM_missing_rows[0] = FM_missing_rows[1] = FM_ALL_BANDS;
        FM_evf_repaint = 1;
    }
    FM_export_pending = 1;
}

static void FM_page_opacity_rows(unsigned int destination, unsigned int row_words,
                                 unsigned int top, unsigned int bottom)
{
    if (XPP_GL_HARDWARE_MENU_OPACITY || FM_page_percent >= 100u || bottom <= top) return;
    const unsigned int row_bytes = row_words * 4u;
    const unsigned int address = destination + top * row_bytes;
    const unsigned int bytes = (bottom - top) * row_bytes;
#if XPP_GL_EVF_DOUBLE_BUFFER
    const int cached = FM_scanout_back && destination >= FM_scanout_back &&
        destination - FM_scanout_back < FM_EVF_BYTES;
    if (cached) FM_Caches_transfer((const void *)(uintptr_t)address, bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
#endif
    FM_xpp_alpha_scale(address, bytes / 4u, FM_page_percent);
#if XPP_GL_EVF_DOUBLE_BUFFER
    if (cached) FM_Caches_transfer((const void *)(uintptr_t)address, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
#endif
}

static int FM_export_window(const struct xpp_gl_backing *backing)
{
    /* The EVF page is exported by FM_export_evf, band by band. */
    if (FM_panel == FM_XPP_PANEL_EVF) return 0;
    FM_page_opacity_sync();
    if (FM_resolve_retained) {
        if (FM_view.premultiplied_alpha)
            FM_resolve_timed(backing, FM_RENDER_HEIGHT, 0, 0, FM_RENDER_WIDTH, FM_RENDER_HEIGHT);
        FM_resolve_retained = 0;
        FM_missing_rows[0] = FM_missing_rows[1] = FM_ALL_BANDS;
    }
    if (FM_hidden || !__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE) ||
        !FM_export_pending) return 0;
    if (!FM_xpp_window_available()) {
        /* A view-mode switch clears stock's window bits for a few commits:
         * keep the frame request and wait, do not hide the page. */
        if (FM_xpp_window_settling()) return 0;
        /* The window went away under the page (the LCD slept or dimmed, the
         * EVF took over, or stock left a mode that covers the menu): this
         * frame cannot be exported and no boundary would ask again, so an open
         * page would stay invisible over stock's scene for ever. Give the
         * export back and leave the page hidden; the next show, once the
         * window is back, draws it again. */
        FM_export_lost = 1;
        return 0;
    }
    if (!FM_xpp_window_export_ready()) return 0;
    const unsigned int base = FM_scanout_pixels();
    const unsigned int index = FM_xpp_window_front() == base ? 1u : 0u;
#if XPP_GL_EVF_DOUBLE_BUFFER
    const unsigned int target = index ? FM_scanout_back : base;
#else
    const unsigned int target = base + index * FM_SCANOUT_BYTES;
#endif
    uint64_t missing = FM_missing_rows[index];
    while (missing) {
        if (!__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE) ||
            FM_xpp_window_retiring()) return 0;
        const unsigned int top = __builtin_ctzll(missing);
        unsigned int bottom = top + 1u;
        while (missing & (UINT64_C(1) << bottom)) ++bottom;
        const int result = FM_xpp_export_band(&FM_session, backing, target, FM_SCANOUT_BYTES,
            FM_RENDER_HEIGHT, top * FM_BAND_ROWS, bottom * FM_BAND_ROWS);
        if (result) return result;
        FM_page_opacity_rows(target, FM_BACKING_WIDTH, top * FM_BAND_ROWS, bottom * FM_BAND_ROWS);
        xpp_gl_window_bands_record += bottom - top;
        missing &= ~((UINT64_C(1) << bottom) - 1u);
    }
    /* A page stays unavailable until the display acknowledges its replacement. */
    FM_stats.buffers = 2;
    if (!__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE)) return 0;
    if (!FM_xpp_window_queue(target, FM_retained_opaque, FM_XPP_PANEL_LCD, FM_page_percent)) return 0;
    FM_missing_rows[index] = 0;
    FM_export_pending = 0;
    ++xpp_gl_window_frames_record;
    FM_frame_exported();
    ++FM_stats.frames;
    if (FM_continuous || FM_uncapped) FM_requested = 1;
    return 0;
}

/* The renderer replays the same 720x540 layout over the native 1024x768
 * scanout in scratch-sized bands. Both complete images are linear. Only
 * the acknowledged boundary frees the previous front. */
/* A band's straight-alpha pass: the view's list for the band when it gave
 * one (the playback grid is mostly transparent over the picture plane, and
 * every pixel read is uncached in PLAY), else every drawn row. */
volatile unsigned int xpp_gl_evf_resolve_pixels_record;
static void FM_resolve_band(const struct xpp_gl_backing *backing,
                            const struct FM_GLBandDamage *rows,
                            unsigned int top, unsigned int bottom)
{
    /* One pass per 8-row tile strip over the union of the listed columns,
     * widened to whole tiles: the vector path takes every pixel (the scalar
     * edges read 4 bytes a load from uncached memory), and no pixel is
     * converted twice where the margins of two entries overlap. */
    for (unsigned int strip = top & ~7u; strip < bottom; strip += 8u) {
        int left = (int)FM_EVF_PAGE_WIDTH, right = 0;
        if (!rows->resolve) left = 0, right = (int)FM_EVF_PAGE_WIDTH;
        for (unsigned int i = 0; rows->resolve && i < rows->resolve_count; ++i) {
            const struct FM_Rect r = rows->resolve[i];
            if (r.top >= (int)strip + 8 || r.bottom <= (int)strip) continue;
            if (r.left < left) left = r.left;
            if (r.right > right) right = r.right;
        }
        if (left < 0) left = 0;
        right = (right + 7) & ~7;
        if (right > (int)FM_EVF_PAGE_WIDTH) right = (int)FM_EVF_PAGE_WIDTH;
        left &= ~7;
        if (left >= right) continue;
        const unsigned int from = strip > top ? strip : top;
        const unsigned int to = strip + 8u < bottom ? strip + 8u : bottom;
        xpp_gl_evf_resolve_pixels_record += (to - from) * (unsigned int)(right - left);
        FM_resolve_timed(backing, FM_EVF_BAND_HEIGHT, (unsigned int)left, from,
                         (unsigned int)right, to);
    }
}

static int FM_export_evf(struct FM_RenderCall *call, struct FM_GLDamage *damage)
{
    if (!FM_export_pending) return 0;
    if (FM_hidden || !__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE)) return 0;
    if (!FM_xpp_window_available()) {
        if (FM_xpp_window_settling()) return 0;
        FM_export_lost = 1;
        return 0;
    }
    if (!FM_xpp_window_export_ready()) return 0;
    const unsigned int base = FM_scanout_pixels();
    unsigned int target = base;
#if XPP_GL_EVF_DOUBLE_BUFFER
    const unsigned int index = FM_scanout_single_evf ? 0u : (FM_xpp_window_front() == base ? 1u : 0u);
    if (index) target = FM_scanout_back;
#endif
    if (FM_view.draw) FM_view.draw(FM_view.context, call->now_ms);
    if (FM_deferred) {
        FM_deferred = 0;
        return 0;
    }
    for (unsigned int band = 0; band < FM_EVF_BANDS; ++band) {
        if (!__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE) ||
            FM_xpp_window_retiring()) return 0;
        struct FM_GLBandDamage rows = {0};
#if XPP_GL_EVF_DOUBLE_BUFFER
        rows.missed = FM_evf_missed[index][band];
#endif
        const int drawn = FM_view.draw_band(FM_view.context, band,
                                            band ? XPP_GL_EVF_BAND_VIEWPORT_Y : 0u, &rows);
        if (drawn < 0) return drawn;
        if (!drawn) continue;
        const unsigned int top = rows.drawn.top, bottom = rows.drawn.bottom;
        ++xpp_gl_evf_draw_bands_record;
        xpp_gl_evf_draw_rows_record += bottom - top;
        gles_finish();
        const int result = xpp_gl_session_color_backing(&FM_session, &call->backing);
        if (result) return result;
        if (FM_view.premultiplied_alpha &&
            (!XPP_GL_EVF_SKIP_OPAQUE_RESOLVE || !damage->opaque))
            FM_resolve_band(&call->backing, &rows, top, bottom);
        const unsigned int offset = band * FM_EVF_BAND_HEIGHT * FM_EVF_ROW_BYTES;
        if (FM_xpp_export_band(&FM_session, &call->backing, target + offset,
                               FM_EVF_BYTES - offset, FM_EVF_BAND_HEIGHT,
                               top, bottom)) return XPP_GL_SESSION_COPY;
        FM_page_opacity_rows(target + offset, FM_EVF_PAGE_WIDTH, top, bottom);
#if XPP_GL_EVF_DOUBLE_BUFFER
        if (!FM_scanout_single_evf) FM_band_miss(&FM_evf_missed[index ^ 1u][band], rows.changed);
#endif
        ++xpp_gl_evf_export_bands_record;
        xpp_gl_evf_export_rows_record += bottom - top;
    }
    FM_retained_opaque = damage->opaque;
#if XPP_GL_EVF_DOUBLE_BUFFER
    FM_stats.buffers = FM_scanout_single_evf ? 1u : 2u;
#else
    FM_stats.buffers = 1u;
#endif
    if (!__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE) ||
        !FM_xpp_window_queue(target, FM_retained_opaque, FM_XPP_PANEL_EVF, FM_page_percent)) return 0;
#if XPP_GL_EVF_DOUBLE_BUFFER
    memset(FM_evf_missed[index], 0, sizeof FM_evf_missed[index]);
#endif
    FM_view.bands_queued(FM_view.context);
    call->rendered = 1;
    FM_evf_repaint = 0;
    FM_export_pending = 0;
    ++xpp_gl_window_frames_record;
    FM_frame_exported();
    ++FM_stats.frames;
    if (FM_continuous || FM_uncapped) FM_requested = 1;
    return 0;
}

static int FM_render_context(void *opaque)
{
    struct FM_RenderCall *call = opaque;
    struct FM_GLDamage damage = {.right = FM_RENDER_WIDTH, .bottom = FM_RENDER_HEIGHT};
    int result;
    const int banded = FM_panel == FM_XPP_PANEL_EVF && FM_scanout_lease;
    if (XPP_GL_EVF_DOUBLE_BUFFER && !banded && FM_session.height == FM_EVF_BAND_HEIGHT)
        return 0;
    if (banded && (!FM_view.configure_bands || !FM_view.draw_band || !FM_view.bands_queued))
        return XPP_GL_SESSION_STATE;
    /* A percentage change invalidates all EVF bands. The renderer must see
     * that before computing damage, even if no frame is pending yet. */
    if (banded) FM_page_opacity_sync();
    if (FM_view.configure_bands)
        FM_view.configure_bands(FM_view.context, banded ? FM_EVF_BANDS : 0,
                                banded ? FM_EVF_VIEWPORT_HEIGHT : 0,
                                banded ? FM_BAND_ROWS : 0, banded && FM_evf_repaint);
    if (FM_view.prepare_draw) {
        result = FM_view.prepare_draw(FM_view.context, &damage);
        if (result > 0) {
            /* The renderer is not ready to publish this revision yet. Leave
             * the frame unprepared so an explicit requestFrame can retry;
             * only publisher BUSY waits for the next stock output boundary. */
            if (!FM_backing_rendered || !FM_scanout_lease || !FM_lcd_backing_valid ||
                !FM_export_pending || FM_hidden || FM_panel == FM_XPP_PANEL_EVF) return 0;
            gles_finish();
            result = xpp_gl_session_color_backing(&FM_session, &call->backing);
            return result ? result : FM_export_window(&call->backing);
        }
        if (result < 0) return result;
    }
    call->prepared = 1;
    FM_stamp_at(FM_STAMP_PREPARED);
    /* Stock timing can change before the UI task publishes its new layout. */
    if (FM_scanout_lease && damage.bottom !=
        (FM_panel == FM_XPP_PANEL_EVF ? XPP_GL_EVF_LOGICAL_HEIGHT : FM_RENDER_HEIGHT)) {
        if (FM_view.finish_draw) FM_view.finish_draw(FM_view.context);
        return 0;
    }
    if (FM_panel == FM_XPP_PANEL_EVF && FM_scanout_lease) {
        if (damage.right > damage.left && damage.bottom > damage.top) FM_export_pending = 1;
        if (FM_deferred) {
            FM_deferred = 0;
            return 0;
        }
        result = FM_export_evf(call, &damage);
        if (FM_view.finish_draw) FM_view.finish_draw(FM_view.context);
        return result;
    }
    if (FM_view.draw) FM_view.draw(FM_view.context, call->now_ms);
    if (FM_view.finish_draw) FM_view.finish_draw(FM_view.context);
    FM_stamp_at(FM_STAMP_DRAWN);
    if (FM_scanout_lease && FM_deferred) {
        FM_deferred = 0;
        return 0;
    }
    gles_finish();
    FM_stamp_at(FM_STAMP_FINISHED);
    result = xpp_gl_session_color_backing(&FM_session, &call->backing);
    if (result) return result;
    call->rendered = 1;
    FM_backing_rendered = 1;
    if (FM_scanout_lease) {
        FM_lcd_backing_valid = 1;
        FM_include_damage(&call->backing, &damage);
        return FM_export_window(&call->backing);
    }
    return 0;
}

static void FM_publish_render(struct FM_RenderCall *call)
{
    unsigned char *rgba = 0;
    unsigned int sequence;
    int result = xpp_osd_publish_begin(&rgba);
    if (result == XPP_OSD_PUBLISH_BUSY) {
        FM_deferred = 1;
        return;
    }
    if (result == XPP_OSD_PUBLISH_NO_STORAGE || result == XPP_OSD_PUBLISH_MODE) {
        FM_hide_now();
        return;
    }
    if (result) { FM_fail(result); return; }
    result = xpp_gl_backing_copy_rgba(&call->backing, 0, 0,
        FM_RENDER_WIDTH, FM_RENDER_HEIGHT, rgba, XPP_OSD_PUBLISH_STRIDE);
    if (result) {
        (void)xpp_osd_publish_cancel();
        FM_fail(result);
        return;
    }
    result = xpp_osd_publish_commit();
    if (result == XPP_OSD_PUBLISH_MODE) {
        FM_hide_now();
        return;
    }
    if (result) { FM_fail(result); return; }
    sequence = xpp_osd_publish_published_sequence();
    FM_stats.frames++;
    FM_stats.last_draw_ms = FM_now_ms() - call->now_ms;
    if (!FM_hidden && __atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE)) {
        FM_ack_sequence = sequence;
        result = xpp_osd_publish_request_redraw();
        if (result < 0 && result != XPP_OSD_PUBLISH_MODE) FM_fail(result);
    }
    if (FM_continuous || FM_uncapped) FM_requested = 1;
}

/* The graphics pool ran out of memory while a frame was drawn (camera,
 * 2026-12-25: the Fn page while the live preview held its extra planes). The
 * front page stays on screen. The view gives its textures back and draws the
 * whole page again, and the wait record asks the preview for a plane. Only a
 * shortage that lasts FM_MEMORY_WAIT_MS fails the display. */
enum { FM_GL_OUT_OF_MEMORY = 0x505, FM_MEMORY_WAIT_MS = 3000,
       FM_MEMORY_RETRY_MS = 60 };   /* between tries: about two preview frames */
#define FM_WAIT_FOR_DRAW 1u         /* no artwork id: those carry a type byte */
volatile unsigned int xpp_gl_memory_retries_record;
static unsigned int FM_memory_since_ms, FM_memory_reset, FM_memory_retry_ms;
static int FM_panel_changed_context(void *context);

/* A job that answers "busy" runs again only after stock's next graphics request, and a still
 * menu has none (emulator, 2026-12-25: the Fn page stayed frozen): a timer brings the next try. */
static struct x70_timer FM_memory_timer;
static unsigned int FM_memory_timer_on;
static void FM_memory_timer_tick(void)
{
    __atomic_store_n(&FM_memory_timer_on, 0u, __ATOMIC_RELEASE);
    FM_schedule_frame();
}

/* Ends the wait for memory: the frame was drawn, or the display failed or closes. */
static void FM_memory_clear(void)
{
    if (__atomic_exchange_n(&FM_memory_timer_on, 0u, __ATOMIC_ACQ_REL))
        (void)x70_timer_stop(&FM_memory_timer);
    FM_memory_since_ms = FM_memory_reset = 0;
    if (xpp_gl_artwork_wait_record == FM_WAIT_FOR_DRAW) xpp_gl_artwork_wait_record = 0;
}

static int FM_retry_for_memory(void)
{
    const unsigned int now = FM_now_ms();
    if (!FM_memory_since_ms) FM_memory_since_ms = now ? now : 1u;
    if (!FM_view.panel_changed || now - FM_memory_since_ms >= FM_MEMORY_WAIT_MS) return 0;
    ++xpp_gl_memory_retries_record;
    if (!xpp_gl_artwork_wait_record) xpp_gl_artwork_wait_record = FM_WAIT_FOR_DRAW;
    FM_session.gl_error = 0;
    FM_memory_reset = 1;
    FM_backing_rendered = 0;
    FM_lcd_backing_valid = 0;
    FM_evf_repaint = 1;
    FM_requested = 1;
    FM_memory_retry_ms = now;
    if (!__atomic_exchange_n(&FM_memory_timer_on, 1u, __ATOMIC_ACQ_REL) &&
        x70_timer_start(&FM_memory_timer, X70_TIMER_ONESHOT, FM_MEMORY_RETRY_MS, FM_memory_timer_tick)) {
        __atomic_store_n(&FM_memory_timer_on, 0u, __ATOMIC_RELEASE);
        return 0;   /* nothing would bring the next try */
    }
    return 1;
}

static int FM_run_frame__crumbed(void)
{
    struct FM_RenderCall call = {0};
    int result;
    if (FM_state != FM_GL_RUNNING) return 0;
    if (FM_deferred) { FM_requested = 1; return 0; }
    if (!FM_scanout_lease && !FM_hidden && FM_ack_sequence) {
        FM_requested = 1;
        FM_deferred = 1;
        return 0;
    }
    if (!__atomic_load_n(&FM_requested, __ATOMIC_ACQUIRE)) return 0;
    /* Another wake during the wait for memory leaves the try to the timer. */
    if (FM_memory_reset && __atomic_load_n(&FM_memory_timer_on, __ATOMIC_ACQUIRE) &&
        FM_now_ms() - FM_memory_retry_ms < 2u * FM_MEMORY_RETRY_MS) return 0;
    if (!FM_take_egl()) return 1;
    if (FM_memory_reset) {
        FM_memory_reset = 0;
        if (FM_session_run(FM_panel_changed_context, 0) == XPP_GL_SESSION_EGL) {
            (void)vglib_egl_unlock();
            FM_fail(XPP_GL_SESSION_EGL);
            return 0;
        }
    }
#if XPP_GL_EVF_DOUBLE_BUFFER
    unsigned int height = FM_panel == FM_XPP_PANEL_EVF ?
        FM_EVF_BAND_HEIGHT : FM_BACKING_HEIGHT;
    if (FM_scanout_lease && FM_session.height != height) {
        result = FM_session_run(FM_resize_backing, &height);
        if (result) {
            (void)vglib_egl_unlock();
            FM_fail(result);
            return 0;
        }
    }
#endif
    if (!__sync_lock_test_and_set(&FM_requested, 0)) {
        (void)vglib_egl_unlock();
        return 0;
    }
    call.now_ms = FM_now_ms();
    FM_frame_started_ms = call.now_ms;
    FM_stamp[FM_STAMP_START] = call.now_ms;
    FM_stamp_set = 1u << FM_STAMP_START;
    if (FM_XppGL_frameStarted) FM_XppGL_frameStarted();
    if (FM_view.frame_event) FM_view.frame_event(FM_view.context, FM_GL_SUBMIT);
    result = FM_session_run(FM_render_context, &call);
    (void)vglib_egl_unlock();
    if (FM_export_lost) {
        /* The window was away when the frame was ready: hand the page back to
         * stock hidden (a later show draws it again) instead of keeping it
         * open and invisible. */
        FM_export_lost = 0;
        FM_export_pending = 0;
        FM_hide_now();
    }
    if (result) {
        if (result == XPP_GL_SESSION_GL && FM_session.gl_error == FM_GL_OUT_OF_MEMORY &&
            FM_retry_for_memory()) return 0;
        FM_fail(result);
        return 0;
    }
    if (!call.prepared) return 0;
    if (call.rendered) FM_memory_clear();
    if (!call.rendered) {
        if (FM_view.frame_event) FM_view.frame_event(FM_view.context, FM_GL_EMPTY_FRAME);
    } else {
        if (!FM_scanout_lease && !FM_hidden) FM_publish_render(&call);
        if (FM_state != FM_GL_FAILED) {
            if (FM_view.frame_event) {
                FM_view.frame_event(FM_view.context, FM_GL_GPU_DONE);
                FM_view.frame_event(FM_view.context, FM_GL_EXPORT_DONE);
            }
        }
    }
    if (FM_requested) FM_schedule_frame();
    return 0;
}
static int FM_run_frame(void)
{
    int result; FM_GL_CRUMB(12u, 0u); result = FM_run_frame__crumbed(); FM_GL_CRUMB(12u, 1u); return result;
}


/* Display acknowledgement. A copied sequence is not yet on the panel: the
 * stock display commit takes the buffer at the next frame event and a later
 * frame boundary follows (xpp-osd-publish records both from the stock
 * callbacks). The output observer runs right after the copy, so wait here on
 * the UI task, in bounded native delays, for that boundary. A sequence that
 * does not arrive in time (no LCD frames, output switched, display asleep) is
 * counted as a timeout and released unconfirmed so the UI cannot stall. */
#define FM_ACK_WAIT_REQUEST 1       /* native delay request; observed ~18 ms */
#define FM_ACK_WAIT_STEPS 6u
extern int dispatch_delay_request(int request);
extern int dispatch_current_task(void);
volatile unsigned int xpp_gl_ack_timeout_record;
volatile unsigned int xpp_gl_ack_wait_steps_record;

static void FM_begin_retirement(void)
{
    if (!FM_scanout_lease) return;
    FM_hidden = 1;
    if (FM_active_display) FM_active_display->gl_visible = 0;
    FM_export_pending = 0;
    FM_window_release_pending = 1;
    FM_release_since_ms = FM_now_ms();
    FM_release_asked = 0;
    FM_xpp_window_retire();
    FM_window_release();
}

unsigned int FM_XppGL_scanoutBlank(void)
{
    /* A panel switch can temporarily withdraw the front of an open menu.
     * Its next stock commit can still carry that menu into PLAY. */
    const uintptr_t lease = (uintptr_t)__atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE);
#if XPP_GL_EVF_DOUBLE_BUFFER
    if (FM_state == FM_GL_RUNNING && FM_stats.flips && lease && FM_scanout_single_evf)
        return (unsigned int)(uintptr_t)FM_evf_single_blank;
#endif
    const unsigned int blank_offset = XPP_GL_EVF_DOUBLE_BUFFER ? 0u : FM_SCANOUT_BYTES * 2u;
    return FM_state == FM_GL_RUNNING && FM_stats.flips && lease ? lease + blank_offset : 0u;
}

void FM_XppGL_preparePlayback(void)
{
    FM_xpp_window_playback_departure();
}

void FM_XppGL_cancelPlayback(void)
{
    FM_xpp_window_playback_return();
}

void FM_XppGL_retireScanout(unsigned int next_mode)
{
    if (FM_state == FM_GL_CLOSED && !__atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&FM_want_visible, 0u, __ATOMIC_RELEASE);
    if (next_mode != FM_GL_MODE_PLAY) FM_xpp_window_playback_return();
    FM_xpp_window_stop_exports();
    __atomic_store_n(&FM_retirement_requested, 1u, __ATOMIC_RELEASE);
    (void)FM_post_work();
    /* The first PLAY buffer cannot arrive until stock advances its mode. */
    if (FM_xpp_window_playback_pending() || dispatch_current_task() != 1) return;
    /* The VGLIB job serializes lease release after any in-flight export.
     * If the boundary is late, stock still receives its mode change. */
    for (unsigned int step = 0; step < FM_ACK_WAIT_STEPS; ++step) {
        if (!__atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE) ||
            __atomic_load_n(&FM_scanout_pool_reset, __ATOMIC_ACQUIRE) ||
            !FM_xpp_window_mode_allows_lease(ui_mode)) break;
        if (dispatch_delay_request(FM_ACK_WAIT_REQUEST)) break;
        (void)FM_post_work();
    }
}

void FM_xpp_gl_resume_lease_mode(void)
{
    FM_xpp_window_playback_return();
    if (FM_xpp_window_retiring()) {
        __atomic_store_n(&FM_retirement_requested, 1u, __ATOMIC_RELEASE);
        (void)FM_post_work();
    }
}

void FM_xpp_gl_observe_pool_reset(unsigned int unused0, unsigned int unused1,
                                 unsigned int unused2, unsigned int unused3)
{
    (void)unused0;
    (void)unused1;
    (void)unused2;
    (void)unused3;
    FM_xpp_window_playback_return();
    FM_XppGraphics_poolWasReset();
    /* A replacement pool can reuse the addresses of a retired lease. */
    if (__atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&FM_scanout_pool_reset, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&FM_want_visible, 0u, __ATOMIC_RELEASE);
        FM_xpp_window_stop_exports();
        __atomic_store_n(&FM_retirement_requested, 1u, __ATOMIC_RELEASE);
        (void)FM_post_work();
    }
}

static void xpp_gl_acknowledge(unsigned int copied_sequence)
{
    unsigned int step, shown;
    if (FM_hidden || !FM_sequence_reached(copied_sequence, FM_ack_sequence)) return;
    for (step = 0;; ++step) {
        shown = xpp_osd_publish_acknowledged_sequence();
        if (FM_sequence_reached(shown, FM_ack_sequence)) break;
        if (step == FM_ACK_WAIT_STEPS) { ++xpp_gl_ack_timeout_record; break; }
        (void)dispatch_delay_request(FM_ACK_WAIT_REQUEST);
        if (FM_hidden) return;
    }
    xpp_gl_ack_wait_steps_record += step;
    FM_ack_sequence = 0;
    ++FM_stats.flips;
    ++FM_second.flips;
    FM_stats.last_flip_wait_ms = FM_now_ms() - FM_last_frame_ms;
    ++xpp_gl_ack_count_record;
    xpp_gl_ack_sequence_record = copied_sequence;
    if (FM_view.presented) FM_view.presented(FM_view.context);
    if (FM_view.after_present) FM_view.after_present(FM_view.context);
}

static void FM_run_output__crumbed(void)
{
    unsigned int mode, sequence, output_calls, copies;
    if (__atomic_exchange_n(&FM_window_output_pending, 0u, __ATOMIC_ACQUIRE)) {
        const unsigned int address = __atomic_load_n(&FM_window_output_address, __ATOMIC_RELAXED);
        if (address && !FM_hidden && FM_state == FM_GL_RUNNING) {
            ++FM_stats.flips;
            ++FM_second.flips;
            FM_stats.last_flip_wait_ms = FM_now_ms() - FM_last_frame_ms;
            ++xpp_gl_ack_count_record;
            xpp_gl_ack_sequence_record = xpp_gl_window_frames_record;
            if (FM_XppGL_frameLatched) FM_XppGL_frameLatched();
            if (FM_view.frame_event) FM_view.frame_event(FM_view.context, FM_GL_OUTPUT_BOUNDARY);
            if (FM_view.presented) FM_view.presented(FM_view.context);
            if (FM_view.after_present) FM_view.after_present(FM_view.context);
        }
        if (FM_export_pending && !FM_hidden && FM_state == FM_GL_RUNNING) {
            if (!address && FM_view.frame_event)
                FM_view.frame_event(FM_view.context, FM_GL_OUTPUT_BOUNDARY);
            FM_deferred = 0;
            FM_requested = 1;
        }
    }
    FM_window_release();
    FM_second_roll(FM_now_ms());
    if (!__sync_lock_test_and_set(&FM_output_pending, 0)) return;
    __sync_synchronize();
    mode = FM_output_mode;
    sequence = FM_output_sequence;
    output_calls = FM_output_calls;
    copies = FM_output_copy_count;
    if (FM_view.frame_event) FM_view.frame_event(FM_view.context, FM_GL_OUTPUT_BOUNDARY);
    if (!FM_scanout_lease) xpp_gl_acknowledge(sequence);
    if (FM_output_observer) FM_output_observer(mode, sequence, output_calls, copies);
    if (FM_deferred) {
        FM_deferred = 0;
        FM_requested = 1;
    }
    if (FM_continuous) FM_requested = 1;
}
static void FM_run_output(void)
{
    FM_GL_CRUMB(11u, 0u); FM_run_output__crumbed(); FM_GL_CRUMB(11u, 1u);
}


static int FM_open_now(void)
{
    int result;
    if (!FM_take_egl()) return 1;
    result = FM_session_op(FM_OP_CREATE, 0, 0);
    if (!result) result = FM_session_run(FM_create_context, &FM_session);
    if (result) (void)FM_session_op(FM_OP_DESTROY, 0, 0);
    (void)vglib_egl_unlock();
    if (result) { FM_fail(result); return 0; }
    FM_stats.depth_bits = 0;
    ++xpp_gl_open_count_record;
    if (__atomic_compare_exchange_n(&FM_state, &(enum FM_GLDisplayState){FM_GL_OPENING},
                                      FM_GL_RUNNING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        FM_active_display->session_state = FM_GL_RUNNING;
        if (FM_view.initialized) FM_view.initialized(FM_view.context);
    }
    return 0;
}

int FM_GLDisplay_open(struct FM_GLDisplay *display, const struct FM_GLView *view,
                      const struct FM_GLContextConfig *config,
                      const struct FM_GLDisplayStorage *storage, int hidden)
{
    int result;
    if (!display || !view || !view->draw || !config ||
        FM_state != FM_GL_CLOSED || __atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE))
        return XPP_GL_SESSION_STATE;
    FM_active_display = display;
    display->session.view = *view;
    display->session.config = *config;
    (void)storage;
    FM_view = *view;
    FM_memory_clear();
    FM_backing_rendered = 0;
    FM_lcd_backing_valid = 0;
    FM_evf_repaint = 1;
    FM_hidden = 1;
    FM_present_requested = 0;
    __atomic_store_n(&FM_want_visible, !hidden, __ATOMIC_RELEASE);
    FM_released = 0;
    display->released = 0;
    display->gl_visible = 0;
    FM_stats = (struct FM_GLStats){
        .width = FM_RENDER_WIDTH, .height = FM_RENDER_HEIGHT, .buffers = 1,
        .render_width = FM_RENDER_WIDTH, .render_height = FM_RENDER_HEIGHT};
    if (!FM_publisher_observer_installed) {
        xpp_osd_publish_set_output_observer(FM_publisher_output);
        FM_publisher_observer_installed = 1;
    }
    FM_set_state(FM_GL_OPENING);
    result = FM_post_work();
    if (result) FM_fail(result);
    return result;
}

static void FM_present_now(void)
{
    if (FM_scanout_lease) {
        if (!FM_xpp_window_front()) {
            FM_export_pending = 1;
            FM_requested = 1;
        }
        return;
    }
    FM_ack_sequence = xpp_osd_publish_published_sequence();
    if (xpp_osd_publish_request_redraw() < 0) FM_fail(XPP_GL_SESSION_STATE);
}

int FM_XppGL_waitingForGraphics(void)
{
    return __atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE) &&
           !__atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE) &&
           xpp_gl_lease_reason_record == FM_LEASE_NO_MEMORY;
}

/* The graphics pool had no room for the page, which stays hidden behind stock's
 * scene. Like a frame without memory (FM_memory_timer), the next try needs a
 * timer: a still menu makes no graphics request that would bring it. */
enum { FM_LEASE_RETRY_LIMIT = FM_MEMORY_WAIT_MS / FM_MEMORY_RETRY_MS };
static struct x70_timer FM_lease_timer;
static unsigned int FM_lease_timer_on, FM_lease_retries;
static void FM_lease_timer_tick(void)
{
    __atomic_store_n(&FM_lease_timer_on, 0u, __ATOMIC_RELEASE);
    if (FM_state == FM_GL_RUNNING && FM_XppGL_waitingForGraphics()) (void)FM_post_work();
}

/* Nonzero when a timer brings the next try. */
static int FM_lease_retry_later(void)
{
    if (__atomic_load_n(&FM_lease_timer_on, __ATOMIC_ACQUIRE)) return 1;
    if (FM_lease_retries >= FM_LEASE_RETRY_LIMIT) return 0;
    ++FM_lease_retries;
    __atomic_store_n(&FM_lease_timer_on, 1u, __ATOMIC_RELEASE);
    if (!x70_timer_start(&FM_lease_timer, X70_TIMER_ONESHOT, FM_MEMORY_RETRY_MS, FM_lease_timer_tick))
        return 1;
    __atomic_store_n(&FM_lease_timer_on, 0u, __ATOMIC_RELEASE);
    return 0;
}

/* Zero when the page needs no other try. While it must stay hidden: 1 when the
 * job should run after stock's next request, -1 when a timer runs it. */
static int FM_show_now(void)
{
    FM_scanout_epoch_check();
    if (FM_window_release_pending || FM_xpp_window_retiring()) return 0;
    if (!FM_scanout_lease && FM_xpp_window_mode_allows_lease(ui_mode)) {
        /* REC and set-up present only through the LCD window. The OSD publish
         * fallback replaces stock's own scene, and on the camera it showed a
         * blank or stale picture over a menu that still took keys. Without a
         * lease the page stays hidden, stock keeps drawing its menu, and the
         * next VGLIB request or the lease timer tries again. */
        struct FM_XppWindowRegisters seen;
        const unsigned int reason = FM_xpp_window_unavailable_reason(&seen);
        const unsigned int image_bytes = XPP_GL_EVF_DOUBLE_BUFFER && FM_panel == FM_XPP_PANEL_EVF ?
            FM_EVF_BYTES : FM_SCANOUT_BYTES;
#if XPP_GL_EVF_DOUBLE_BUFFER
        unsigned int height = FM_panel == FM_XPP_PANEL_EVF ? FM_EVF_BAND_HEIGHT : FM_BACKING_HEIGHT;
        if (!reason && FM_session.height != height) {
            if (!FM_take_egl()) return 1;
            const int result = FM_session_run(FM_resize_backing, &height);
            (void)vglib_egl_unlock();
            if (result) {
                FM_fail(result);
                return 0;
            }
        }
#endif
#if XPP_GL_EVF_DOUBLE_BUFFER
        if (!FM_xpp_scanout_boot_ready()) return 1;
#endif
        const unsigned int epoch = FM_XppGraphics_poolEpoch();
        const unsigned int lease_bytes = (XPP_GL_EVF_DOUBLE_BUFFER ? 1u : 2u) * image_bytes
            + FM_PLAYBACK_BLANK_BYTES;
        void *lease = reason ? 0 : FM_XppGraphics_reservePage(lease_bytes, 64u);
#if XPP_GL_EVF_DOUBLE_BUFFER
        int single_evf = 0;
        if (!lease && !reason && FM_panel == FM_XPP_PANEL_EVF) {
            if (++FM_evf_lease_retries >= 4u) {
                const unsigned int back = FM_xpp_scanout_claim_back();
                if (back) {
                    FM_scanout_back = back;
                    lease = (void *)(uintptr_t)back;
                    single_evf = 1;
                }
            }
        }
#endif
        if (!lease) {
            xpp_gl_lease_registers_record = seen;
            xpp_gl_lease_reason_record = reason ? reason : FM_LEASE_NO_MEMORY;
            ++xpp_gl_lease_failures_record;
            /* A busy job would also hold back the timer's wake. */
            return reason || !FM_lease_retry_later() ? 1 : -1;
        }
        /* The epoch is read before the lease: a reset in between leaves the
         * lease with a stale epoch and it is forgotten, never released. */
        FM_scanout_epoch = epoch;
        FM_lease_retries = 0;
#if XPP_GL_EVF_DOUBLE_BUFFER
        FM_evf_lease_retries = 0;
        FM_scanout_single_evf = single_evf;
        if (!single_evf) {
            memset((unsigned char *)lease, 0, FM_PLAYBACK_BLANK_BYTES);
            FM_scanout_back = FM_xpp_scanout_claim_back();
        }
        FM_scanout_fits_evf = image_bytes == FM_EVF_BYTES;
        for (unsigned int index = 0; index < 2; ++index)
            for (unsigned int band = 0; band < FM_EVF_BANDS; ++band)
                FM_evf_missed[index][band] = (struct FM_GLBandRows){0, FM_EVF_BAND_HEIGHT};
        FM_stats.buffers = single_evf ? 1u : 2u;
#else
        /* One aligned, transparent pixel outside both rendering footprints. */
        memset((unsigned char *)lease + 2u * image_bytes, 0, FM_PLAYBACK_BLANK_BYTES);
        FM_stats.buffers = 2;
#endif
        __atomic_store_n(&FM_scanout_lease, lease, __ATOMIC_RELEASE);
        FM_resolve_retained = 1;
        FM_retained_opaque = 0;
        FM_xpp_window_set_boundary(FM_window_output);
    }
    FM_export_lost = 0;
    FM_evf_repaint = 1;
    FM_hidden = 0;
    FM_active_display->gl_visible = 1;
    ++xpp_gl_show_count_record;
    if (FM_scanout_lease) {
        FM_ack_sequence = 0;
        FM_deferred = 0;
        xpp_osd_publish_set_active(0);
        FM_export_pending = 1;
        FM_requested = 1;
    } else {
        xpp_osd_publish_set_active(1);
        if (xpp_osd_publish_published_sequence()) FM_present_now();
        else FM_requested = 1;
    }
    return 0;
}

/* These bodies' outputs have one size. */
int FM_GLDisplay_matchOutput(struct FM_GLDisplay *display)
{
    (void)display;
    return 0;
}

int FM_GLDisplay_show(struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || FM_state != FM_GL_RUNNING)
        return XPP_GL_SESSION_STATE;
    __atomic_store_n(&FM_want_visible, 1u, __ATOMIC_RELEASE);
    /* A show while a frame is still owed (a view-mode switch left it
     * unexported) asks for that frame again. */
    if (!FM_hidden && FM_export_pending) FM_requested = 1;
    return FM_post_work();
}

void FM_GLDisplay_presentRetained(struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || FM_state != FM_GL_RUNNING ||
        !__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&FM_present_requested, 1u, __ATOMIC_RELEASE);
    (void)FM_post_work();
}

static void FM_hide_now(void)
{
    FM_hidden = 1;
    FM_active_display->gl_visible = 0;
    ++xpp_gl_hide_count_record;
    FM_ack_sequence = 0;
    if (FM_scanout_lease) {
        FM_export_pending = 0;
        FM_xpp_window_hide();
    } else {
        xpp_osd_publish_set_active(0);
        (void)xpp_osd_publish_request_redraw();
    }
}

void FM_GLDisplay_hide(struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || FM_state != FM_GL_RUNNING) return;
    __atomic_store_n(&FM_want_visible, 0u, __ATOMIC_RELEASE);
    (void)FM_post_work();
}

int FM_GLDisplay_hidden(const struct FM_GLDisplay *display)
{
    return !display || !__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE);
}

/* Closes that met a graphics error. */
volatile unsigned int xpp_gl_close_errors_record;
static int FM_close_now(void)
{
    int result = 0;
    if (!FM_take_egl()) return 1;
    FM_memory_clear();
    if (FM_session.context && FM_view.destroy)
        result = FM_session_run(FM_destroy_context, 0);
    /* A close always ends. The view's error (out of memory, most often the
     * reason for this close) does not keep the session; one EGL refusal is
     * tried again, and what a second one leaves is lost to the pool. Failing
     * the display here left it unreleased: the UI task and VGLIB then retried
     * for as long as the camera ran, with the page's memory still taken. */
    int destroyed = FM_session_op(FM_OP_DESTROY, 0, 0);
    if (destroyed) destroyed = FM_session_op(FM_OP_DESTROY, 0, 0);
    if (!result) result = destroyed;
    if (result) {
        FM_stats.error = result;
        FM_stats.gl_error = FM_session.gl_error;
        FM_stats.egl_error = FM_session.egl_error;
        ++xpp_gl_close_errors_record;
    }
    (void)vglib_egl_unlock();
    memset(&FM_view, 0, sizeof FM_view);
    memset(&FM_session, 0, sizeof FM_session);
    memset(&FM_active_display->session, 0, sizeof FM_active_display->session);
    FM_released = !FM_scanout_lease;
    FM_active_display->released = FM_released;
    ++xpp_gl_close_count_record;
    FM_set_state(FM_GL_CLOSED);
    return 0;
}

void FM_GLDisplay_close(struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || FM_state == FM_GL_CLOSED) return;
    __atomic_store_n(&FM_want_visible, 0u, __ATOMIC_RELEASE);
    FM_set_state(FM_GL_CLOSING);
    (void)FM_post_work();
}

/* A retiring scanout lease waits until stock commits a freshly drawn OSD in
 * place of the hidden cover. Stock draws the shooting screen only when
 * something on it changes, and the hide asks for that draw only when stock's
 * menu has already closed (X-T20, BACK from MENU: the cover and the page's
 * storage stayed up to 80 s, until a key changed the screen). While the
 * release waits, let the window ask once for this hide (window.c). */
#define FM_RELEASE_NUDGE_MS 100u
static unsigned int FM_release_nudge_ms;
volatile unsigned int xpp_gl_release_nudges_record;
/* Releases stock never answered: the window was given back without its redraw. */
volatile unsigned int xpp_gl_release_forced_record;
enum { FM_RELEASE_ASK_MS = 1000, FM_RELEASE_ASKS = 2 };

static void FM_nudge_release(void)
{
    if (!FM_window_release_pending || FM_xpp_window_quiet()) return;
    const unsigned int now = FM_now_ms();
    if (now - FM_release_nudge_ms < FM_RELEASE_NUDGE_MS) return;
    FM_release_nudge_ms = now;
    ++xpp_gl_release_nudges_record;
    /* Stock's shooting screen may never come (X-T20, MENU closed during a held
     * scroll: stock stayed on its menu screen). Ask again after each second,
     * then drop the hidden cover, so the next commit restores stock's window
     * and a page can open again. */
    const unsigned int seconds = (now - FM_release_since_ms) / FM_RELEASE_ASK_MS;
    if (seconds > FM_RELEASE_ASKS) {
        if (FM_release_asked <= FM_RELEASE_ASKS) {
            FM_release_asked = FM_RELEASE_ASKS + 1u;
            ++xpp_gl_release_forced_record;
            FM_xpp_window_stop_exports();
        }
        FM_xpp_window_retire();
        return;
    }
    const int again = seconds > FM_release_asked;
    if (again) FM_release_asked = seconds;
    (void)FM_xpp_window_request_native(again);
}

static int FM_panel_changed_context(void *context)
{
    (void)context;
    if (FM_view.panel_changed) FM_view.panel_changed(FM_view.context);
    return 0;
}

static int FM_vglib_job__crumbed(void)
{
    const unsigned int mode = ui_mode;
    const int lease_mode = FM_xpp_window_mode_allows_lease(mode);
#if XPP_GL_EVF_DOUBLE_BUFFER
    (void)FM_xpp_scanout_boot_ready();
#endif
    if (!lease_mode && mode != FM_GL_MODE_PLAY) return 0;
    if (__atomic_exchange_n(&FM_retirement_requested, 0u, __ATOMIC_ACQUIRE)) {
        if (FM_scanout_lease) FM_begin_retirement();
        else FM_xpp_window_released();
    }
    /* A close arriving during this job gets its own wake. Process hide,
       lease retirement, and session close from the same state snapshot. */
    const int closing = __atomic_load_n(&FM_state, __ATOMIC_ACQUIRE) == FM_GL_CLOSING;
    if (FM_active_display && !FM_hidden &&
        (closing || !__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE)))
        FM_hide_now();
    if (FM_hidden && FM_XppOsd_retire()) return 1;
    if (closing && !FM_window_release_pending) FM_begin_retirement();
    FM_nudge_release();
    FM_run_output();
    if (closing) {
        FM_requested = 0;
        FM_deferred = 0;
        xpp_osd_publish_set_active(0);
        return FM_close_now();
    }
    if (!lease_mode) return 0;
    {
        const unsigned int panel = FM_xpp_window_panel();
        if (panel != FM_last_panel) {
            /* The view releases its artwork textures for the new panel; those
             * live in the private session context, so run the callback there
             * (without it the GL delete would not return the textures to the
             * graphics pool). */
            const int in_session = FM_state == FM_GL_RUNNING && FM_session.context;
            if (in_session && FM_view.panel_changed) {
                if (!FM_take_egl()) return 1;
                (void)FM_session_run(FM_panel_changed_context, 0);
                (void)vglib_egl_unlock();
            }
            FM_last_panel = panel;
            FM_panel = panel;
            FM_lcd_backing_valid = 0;
            FM_evf_repaint = 1;
            FM_deferred = 0;
            FM_export_pending = 1;
            FM_requested = 1;
            FM_missing_rows[0] = FM_missing_rows[1] = FM_ALL_BANDS;
            FM_lease_retries = 0;
#if XPP_GL_EVF_DOUBLE_BUFFER
            FM_evf_lease_retries = 0;
            for (unsigned int index = 0; index < 2; ++index)
                for (unsigned int band = 0; band < FM_EVF_BANDS; ++band)
                    FM_evf_missed[index][band] = (struct FM_GLBandRows){0, FM_EVF_BAND_HEIGHT};
#endif
            if (FM_view.panel_changed && !in_session)
                FM_view.panel_changed(FM_view.context);
        }
    }
    if (FM_state == FM_GL_OPENING && FM_open_now()) return 1;
    if (FM_state != FM_GL_RUNNING) return 0;
    if (__atomic_load_n(&FM_want_visible, __ATOMIC_ACQUIRE)) {
#if XPP_GL_EVF_DOUBLE_BUFFER
        if (FM_scanout_lease &&
            ((FM_panel == FM_XPP_PANEL_EVF && !FM_scanout_fits_evf) ||
             (FM_panel == FM_XPP_PANEL_LCD && FM_scanout_fits_evf))) {
            /* The LCD lease has one LCD-sized page. Retire both scanout
             * addresses before reusing page B or taking an EVF-sized page A.
             * Going back to the LCD, retire the EVF lease before the backing
             * grows from 1024x256 to 1024x512: with the EVF lease held the
             * pool's largest free extent was 0x1e0040, short of the 2 MiB
             * backing allocation (probe-mem13, 2026-12-16). */
            if (!FM_window_release_pending) {
                FM_xpp_window_stop_exports();
                FM_xpp_window_hide();
                FM_begin_retirement();
            }
            if (FM_window_release_pending) return 0;
        }
#endif
        if (FM_hidden) {
            const int waiting = FM_show_now();
            if (waiting) return waiting > 0;
        } else if (__atomic_exchange_n(&FM_present_requested, 0u, __ATOMIC_ACQUIRE))
            FM_present_now();
    }
    return FM_run_frame();
}
static int FM_vglib_job(void)
{
    int result; FM_GL_CRUMB(10u, 0u); result = FM_vglib_job__crumbed(); FM_GL_CRUMB(10u, 1u); return result;
}


int FM_XppGL_onScreen(void)
{
    return __atomic_load_n(&FM_scanout_lease, __ATOMIC_ACQUIRE) && !FM_hidden &&
        FM_xpp_window_front() != 0;
}

enum FM_GLDisplayState FM_GLDisplay_state(const struct FM_GLDisplay *display)
{
    return display && display == FM_active_display ?
        __atomic_load_n(&FM_state, __ATOMIC_ACQUIRE) : FM_GL_CLOSED;
}

int FM_GLDisplay_released(const struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || display->released) return 1;
    /* The caller polls while the close finishes. Nothing else may wake VGLIB
     * then (see FM_nudge_release); a queued job is not posted twice. */
    (void)FM_post_work();
    return 0;
}

unsigned int FM_GLDisplay_presentationTime(const struct FM_GLDisplay *display,
                                           unsigned int periods_ahead)
{
    (void)display;
    return FM_now_ms() + (periods_ahead + 1u) * FM_FRAME_PERIOD_MS;
}

void FM_GLDisplay_requestFrame(struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || FM_state != FM_GL_RUNNING) return;
    FM_requested = 1;
    FM_schedule_frame();
}

void FM_GLDisplay_deferFrame(struct FM_GLDisplay *display)
{
    if (display == FM_active_display) FM_deferred = 1;
}

/* The next output pass ends this wait too. */
void FM_GLDisplay_skipFrame(struct FM_GLDisplay *display) { FM_GLDisplay_deferFrame(display); }

void FM_GLDisplay_restoreDrawTarget(struct FM_GLDisplay *display) { (void)display; }
void FM_GLDisplay_setContinuous(struct FM_GLDisplay *display, int continuous)
{
    if (display == FM_active_display) FM_continuous = continuous != 0;
}
void FM_GLDisplay_setUncapped(struct FM_GLDisplay *display, int uncapped)
{
    if (display == FM_active_display) FM_uncapped = uncapped != 0;
}

const struct FM_GLStats *FM_GLDisplay_stats(const struct FM_GLDisplay *display)
{
    if (!display) return 0;
    if (display == FM_active_display) FM_active_display->stats = FM_stats;
    return &display->stats;
}

void FM_GLDisplay_memory(const struct FM_GLDisplay *display,
                         struct FM_AllocatorStats *graphics_heap,
                         struct FM_AllocatorStats *native_memory)
{
    (void)display;
    if (graphics_heap) *graphics_heap = (struct FM_AllocatorStats){0};
    if (native_memory) *native_memory = (struct FM_AllocatorStats){0};
}

struct FM_GLDisplay *FM_GLDisplay_presenting(void)
{
    return FM_hidden ? 0 : FM_active_display;
}

unsigned int FM_GLDisplay_renderStackBytes(void) { return FM_STACK_BYTES; }

unsigned int FM_GLDisplay_memberOffsets[FM_GL_DISPLAY_MEMBER_COUNT] = {
    [FM_GL_DISPLAY_STATS] = offsetof(struct FM_GLDisplay, stats),
    [FM_GL_DISPLAY_SESSION_STATE] = offsetof(struct FM_GLDisplay, session_state),
    [FM_GL_DISPLAY_TARGETS] = offsetof(struct FM_GLDisplay, targets),
    [FM_GL_DISPLAY_FLIP] = offsetof(struct FM_GLDisplay, flip),
    [FM_GL_DISPLAY_EXTRA_BUFFER_ALLOCATION] = offsetof(struct FM_GLDisplay, extra_buffer_allocation),
    [FM_GL_DISPLAY_RENDER_STACK] = offsetof(struct FM_GLDisplay, render_stack),
    [FM_GL_DISPLAY_REQUESTED] = offsetof(struct FM_GLDisplay, schedule.requested),
    [FM_GL_DISPLAY_RENDER_QUEUED] = offsetof(struct FM_GLDisplay, render_queued)
};

unsigned int FM_GLDisplay_memberOffset(unsigned int member)
{
    return member < FM_GL_DISPLAY_MEMBER_COUNT ? FM_GLDisplay_memberOffsets[member] : 0;
}

int FM_GLDisplayStorage_reserveStock(struct FM_GLDisplayStorage *storage,
                                     unsigned int width, unsigned int height,
                                     unsigned int retained)
{
    (void)storage;
    (void)width;
    (void)height;
    (void)retained;
    return XPP_GL_SESSION_STATE;
}

void FM_GLDisplayStorage_releaseStock(struct FM_GLDisplayStorage *storage)
{
    if (storage) memset(storage, 0, sizeof *storage);
}

void xpp_gl_set_output_observer(xpp_osd_publish_output_observer observer)
{
    FM_output_observer = observer;
    if (!FM_publisher_observer_installed) {
        xpp_osd_publish_set_output_observer(FM_publisher_output);
        FM_publisher_observer_installed = 1;
    }
}
