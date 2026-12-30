#include "fm_gl_display.h"
#include "xpp_gl_session.h"
#include "xpp_osd_publish.h"
#include "x70_menu.h"
#include "x70_gles.h"
#include "api.h"
#include "x70mod.h"
#include "fm_task_stack.h"
#include "fm_allocators.h"
#include <stddef.h>
#include <string.h>

#define FM_RENDER_WIDTH 720u
#define FM_RENDER_HEIGHT 480u
#ifdef XP4_TARGET
/* The native pixmap surface backing extent (xpp-gl-session); default to the logical layout
 * extent and let per-target compile flags override it (X-T4 backs a 912x600 surface). */
#ifndef FM_BACKING_WIDTH
#define FM_BACKING_WIDTH FM_RENDER_WIDTH
#endif
#ifndef FM_BACKING_HEIGHT
#define FM_BACKING_HEIGHT FM_RENDER_HEIGHT
#endif
#else
#define FM_BACKING_WIDTH 1024u
#define FM_BACKING_HEIGHT 512u
#endif
/* The LCD-visible viewport extent copied to the publisher; default to the logical layout
 * extent and let per-target compile flags override it (X-T4 shows a 900x600 region). */
#ifndef FM_VIEWPORT_WIDTH
#define FM_VIEWPORT_WIDTH FM_RENDER_WIDTH
#endif
#ifndef FM_VIEWPORT_HEIGHT
#define FM_VIEWPORT_HEIGHT FM_RENDER_HEIGHT
#endif
#define FM_FRAME_PERIOD_MS 33u
/* The stock GL driver and the shared renderer nest deeply; the UI task's own
 * stack overflowed its kernel guard in the emulator. Session work runs on this
 * stack instead; its lowest words are a guard checked after every run. */
#define FM_STACK_BYTES 0x10000u
#define FM_STACK_GUARD_WORDS 8u
#define FM_STACK_GUARD 0xa5a5a5a5u

void xpp_gl_render_viewport(unsigned short *width, unsigned short *height)
{
    /* Stock GLES uses the attachment extent for projection. The publisher
     * copies the lower-left LCD-sized region of that texture. */
    *width = FM_VIEWPORT_WIDTH;
    *height = FM_VIEWPORT_HEIGHT;
}

static struct xpp_gl_session FM_session;
#ifdef XP4_TARGET
/* Used only while a session runs (menu open): a block of the graphics-pool reservation
 * (lib/memory/xp4/graphics), taken with the first session, which opens only after the runtime's own
 * buffers exist. Hot: every GL call nests on it, and the pool is uncached. */
#include "fm_graphics_pool.h"
#include "x70_lifetime.h"
extern void Focalized_xt3MemRecordNote(unsigned int part, unsigned int bytes, int heap)
    __attribute__((weak));
static unsigned int *xpp_gl_session_stack;
#else
/* Used only while a session runs (menu open), long after the bulk region is cleared. */
unsigned int xpp_gl_session_stack[FM_STACK_BYTES / 4u] X70_DATA_REGION_BULK(xpp_gl_session_stack)
    __attribute__((aligned(8)));
#endif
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
#ifdef XP4_TARGET
/* Native-clock milliseconds of the latest frame's steps, for timing a key on the camera: the frame
 * step started, the GL render and backing finished, the frame was published, the UI task saw the
 * stock output copy it, and the acknowledge wait ended (shown, or timed out). */
volatile struct { unsigned int start, rendered, published, copied, shown; } xpp_gl_frame_ms_record;
/* Per open (cleared by FM_GLDisplay_show), for reading on the camera: frame runs that got past
 * the deferral gate (frames_started), runs and requests that found a held frame (deferred_runs,
 * deferred_requests), held frames the renderer reported (holds), retries from a stock output
 * pass (output_retries), published frames and flips; show_ms is when the open reached show, and
 * first_frame_ms when the first frame passed the deferral gate (0 before). */
volatile struct {
    unsigned int show_ms, first_frame_ms, request_calls, run_calls, deferred_runs,
        deferred_requests, holds, frames_started, output_retries, frames, flips;
} xpp_gl_open_record;
#define FM_OPEN_COUNT(field) (++xpp_gl_open_record.field)
/* Frames the renderer built while the session was hidden (a warm-up): they are not published, so
 * no staging frame is taken or copied for them; and when the latest was built. */
volatile unsigned int xpp_gl_hidden_frames_record;
volatile unsigned int xpp_gl_hidden_frame_ms_record;
#else
#define FM_OPEN_COUNT(field) ((void)0)
#endif
#ifdef XP4_TARGET
#define FM_FRAME_MS(field) (xpp_gl_frame_ms_record.field = FM_now_ms())
#else
#define FM_FRAME_MS(field) ((void)0)
#endif
#define FM_stats xpp_gl_stats_record
#define FM_state xpp_gl_state_record
static struct FM_GLDisplay *FM_active_display;

static void FM_set_state(enum FM_GLDisplayState state)
{
    FM_state = state;
    if (FM_active_display) FM_active_display->session_state = state;
}
static volatile unsigned int FM_hidden = 1;
static volatile unsigned int FM_released = 1;
static volatile unsigned int FM_requested;
static volatile unsigned int FM_frame_queued;
static volatile unsigned int FM_output_queued;
static volatile unsigned int FM_output_pending;
static volatile unsigned int FM_deferred;
static volatile unsigned int FM_continuous;
static volatile unsigned int FM_uncapped;
static volatile unsigned int FM_output_mode;
static volatile unsigned int FM_output_sequence;
static volatile unsigned int FM_output_calls;
static volatile unsigned int FM_output_copy_count;
static volatile unsigned int FM_ack_sequence;
/* An unchanged frame was acknowledged; its after_present waits for the next output boundary. */
static volatile unsigned int FM_unchanged_presented;
#ifdef XP4_TARGET
static volatile unsigned int FM_ack_waits;
#endif
static xpp_osd_publish_output_observer FM_output_observer;
static unsigned int FM_publisher_observer_installed;

static unsigned int FM_now_ms(void)
{
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    return (unsigned int)milliseconds;
}

static int FM_sequence_reached(unsigned int current, unsigned int requested)
{
    return requested && (int)(current - requested) >= 0;
}

static void FM_fail(int error)
{
    FM_stats.error = error;
    FM_set_state(FM_GL_FAILED);
    FM_requested = 0;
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
        run->result = xpp_gl_session_create(&FM_session, FM_BACKING_WIDTH, FM_BACKING_HEIGHT);
    else if (run->op == FM_OP_DESTROY)
        run->result = xpp_gl_session_destroy(&FM_session);
    else
        run->result = xpp_gl_session_run(&FM_session, run->function, run->context);
}

/* Stock EGL keeps the bound API and current contexts in globals, and every
 * stock EGL user takes VGLIB's lock. Without it, a VGLIB pass that preempts a
 * GLES session finds GLES bound and its eglCopyBuffers fails, so the stock OSD
 * stops updating. */
extern int vglib_egl_lock(void);
extern int vglib_egl_unlock(void);

/* A session operation on the private stack, holding the stock EGL lock. Not
 * reentrant: callers run on the UI task, one at a time. */
static int FM_session_op(enum FM_StackOp op, int (*function)(void *), void *context)
{
    struct FM_StackRun run = {op, function, context, 0};
    unsigned int i;
#ifdef XP4_TARGET
    if (!xpp_gl_session_stack) {
        /* Hot: every GL call nests on it. Stock's cached heap when it has room, else the pool. */
        xpp_gl_session_stack = x70_malloc_stock(FM_STACK_BYTES);
        if (!xpp_gl_session_stack) xpp_gl_session_stack = FM_graphics_pool_data(FM_STACK_BYTES);
        if (xpp_gl_session_stack && Focalized_xt3MemRecordNote)
            Focalized_xt3MemRecordNote(4u, FM_STACK_BYTES,
                                       !FM_graphics_pool_contains(xpp_gl_session_stack));
    }
    if (!xpp_gl_session_stack) return XPP_GL_SESSION_STATE;
#endif
    for (i = 0; i < FM_STACK_GUARD_WORDS; ++i) xpp_gl_session_stack[i] = FM_STACK_GUARD;
    (void)vglib_egl_lock();
    FM_Tasks_callOnStack(xpp_gl_session_stack + FM_STACK_BYTES / 4u, FM_stack_run, &run);
    (void)vglib_egl_unlock();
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

static void FM_schedule_frame(void);
static void FM_run_frame(void);
static void FM_run_output(void);

static void FM_schedule_output(void)
{
    if (__sync_bool_compare_and_swap(&FM_output_queued, 0, 1) &&
        x70_menu_post(FM_run_output))
        __sync_lock_release(&FM_output_queued);
}

static void FM_publisher_output(unsigned int mode, unsigned int sequence,
                                unsigned int output_calls, unsigned int copy_count)
{
    FM_output_mode = mode;
    FM_output_sequence = sequence;
    FM_output_calls = output_calls;
    FM_output_copy_count = copy_count;
    __sync_synchronize();
    __sync_lock_test_and_set(&FM_output_pending, 1);
    FM_schedule_output();
}

static int FM_create_context(void *opaque)
{
    struct xpp_gl_session *session = opaque;
    int result = FM_view.create ? FM_view.create(FM_view.context) : 0;
    if (result) return result;
    gles_finish();
    session->framebuffer_status = 0x8cd5u;
    return 0;
}

static int FM_destroy_context(void *opaque)
{
    (void)opaque;
    if (FM_view.destroy) FM_view.destroy(FM_view.context);
    gles_finish();
    return 0;
}

/* The body's scanout takes the committed frame (xpp-osd-publish/xp4/scanout_*.c). */
extern void xpp_osd_publish_commit_frame(unsigned int sequence);
#ifdef XP4_TARGET
/* With frame buffers of its own (XP4_GL_SCANOUT_FRAMES) the scanout also takes the drawn frame while
 * its GL session is current, and reports the refresh that shows it. A report that is overdue (the
 * display stopped) goes back to a stock pass. */
extern int xpp_osd_publish_scanout_render(void);
extern int xpp_osd_publish_scanout_ready(void);
extern int xpp_osd_publish_scanout_report_overdue(void);
extern unsigned int gles_get_current_error(void); /* xpp-gles */
#endif

struct FM_RenderCall {
    unsigned int now_ms;
    struct xpp_gl_backing backing;
#ifdef XP4_TARGET
    struct FM_GLDamage damage; /* what this frame changed in the backing; full until drawn */
#endif
    int prepared;
    int rendered;
};

#ifdef XP4_TARGET
static unsigned int FM_damage_lost;
static void FM_note_damage(const struct FM_GLDamage *damage);
#endif

static int FM_render_context(void *opaque)
{
    struct FM_RenderCall *call = opaque;
    struct FM_GLDamage damage = {0};
    int result, together = 0;
#ifdef XP4_TARGET
    damage = (struct FM_GLDamage){.right = FM_RENDER_WIDTH, .bottom = FM_RENDER_HEIGHT};
#endif
    if (FM_view.prepare_draw) {
        result = FM_view.prepare_draw(FM_view.context, &damage);
        if (result > 0) {
            /* The renderer is not ready to publish this revision yet. Leave
             * the frame unprepared so an explicit requestFrame can retry;
             * only publisher BUSY waits for the next stock output boundary. */
            FM_OPEN_COUNT(holds);
            return 0;
        }
        if (result < 0) return result;
    }
    call->prepared = 1;
    if (FM_view.draw) FM_view.draw(FM_view.context, call->now_ms);
    if (FM_view.finish_draw) FM_view.finish_draw(FM_view.context);
#ifdef XP4_TARGET
    /* The scanout can take the frame at once: the GPU gets the drawing and the copy together, and is
     * waited for once. */
    together = XP4_GL_SCANOUT_FRAMES && !FM_hidden && xpp_osd_publish_scanout_ready();
#endif
    if (!together) gles_finish();
#ifdef XP4_TARGET
    call->damage = damage;
    if ((damage.right <= damage.left || damage.bottom <= damage.top) &&
        !FM_damage_lost && xpp_osd_publish_published_sequence()) {
        if (together) gles_finish();
        return 0;
    }
#endif
    result = xpp_gl_session_color_backing(&FM_session, &call->backing);
    if (result) {
        if (together) gles_finish();
        return result;
    }
    call->rendered = 1;
#ifdef XP4_TARGET
    if (XP4_GL_SCANOUT_FRAMES && !FM_hidden) {
        /* The session looks for an error after this callback; the scanout's own calls clear it. */
        if (gles_get_current_error()) {
            if (together) gles_finish();
            return XPP_GL_SESSION_GL;
        }
        /* The scanout's copy is of the rows its buffer lacks, this frame's among them. */
        FM_note_damage(&call->damage);
        /* A frame the GPU did not copy is read by the processor next. */
        if (!xpp_osd_publish_scanout_render() && together) gles_finish();
    }
#endif
    return 0;
}

static void FM_schedule_frame(void)
{
#ifdef XP4_TARGET
    if (FM_deferred) FM_OPEN_COUNT(deferred_requests);
#endif
    if (FM_state != FM_GL_RUNNING || FM_deferred) return;
    if (__sync_bool_compare_and_swap(&FM_frame_queued, 0, 1) &&
        x70_menu_post(FM_run_frame)) {
        __sync_lock_release(&FM_frame_queued);
        FM_fail(XPP_GL_SESSION_STATE);
    }
}

#ifdef XP4_TARGET
/* The publisher repaints only the output rows a frame changed (xpp-osd-publish/xp4). */
extern void xpp_osd_publish_note_damage_rect(int left, int top, int right, int bottom);
extern void xpp_osd_publish_note_damage_all(void);

/* A drawn frame that was not published (hidden, publisher busy, failed copy) took its damage with
 * it: the next published frame repaints every row. */
static unsigned int FM_damage_lost;

static void FM_note_damage(const struct FM_GLDamage *damage)
{
    unsigned int i;
    if (FM_damage_lost) {
        FM_damage_lost = 0;
        xpp_osd_publish_note_damage_all();
        return;
    }
    if (damage->count > FM_GL_DAMAGE_RECTS || damage->top < 0 || damage->bottom < damage->top) {
        xpp_osd_publish_note_damage_all();
        return;
    }
    if (!damage->count) {
        xpp_osd_publish_note_damage_rect(damage->left, damage->top, damage->right, damage->bottom);
        return;
    }
    for (i = 0; i < damage->count; ++i)
        xpp_osd_publish_note_damage_rect(damage->rectangles[i].left, damage->rectangles[i].top,
                                         damage->rectangles[i].right, damage->rectangles[i].bottom);
}
#endif

static void FM_publish_render(struct FM_RenderCall *call)
{
    unsigned char *rgba = 0;
    unsigned int sequence;
    int result;
#ifdef XP4_TARGET
    /* A publisher that takes opaque stock-order frames gets them in the one copy pass. */
    unsigned int *words = 0;
    if (FM_hidden) {
        ++xpp_gl_hidden_frames_record;
        FM_damage_lost = 1;
        xpp_gl_hidden_frame_ms_record = FM_now_ms();
        return;
    }
    result = xpp_osd_publish_begin_stock_opaque(&words);
    if (result == XPP_OSD_PUBLISH_MODE) result = xpp_osd_publish_begin(&rgba);
#else
    result = xpp_osd_publish_begin(&rgba);
#endif
    if (result == XPP_OSD_PUBLISH_BUSY) {
#ifdef XP4_TARGET
        FM_damage_lost = 1;
#endif
        FM_deferred = 1;
        return;
    }
    if (result) { FM_fail(result); return; }
#ifdef XP4_TARGET
    if (words)
        result = xpp_gl_backing_copy_stock_opaque(&call->backing, 0, 0,
            FM_VIEWPORT_WIDTH, FM_VIEWPORT_HEIGHT, words, XPP_OSD_PUBLISH_WIDTH);
    else
#endif
    result = xpp_gl_backing_copy_rgba(&call->backing, 0, 0,
        FM_RENDER_WIDTH, FM_RENDER_HEIGHT, rgba, XPP_OSD_PUBLISH_STRIDE);
    if (result) {
#ifdef XP4_TARGET
        FM_damage_lost = 1;
#endif
        (void)xpp_osd_publish_cancel();
        FM_fail(result);
        return;
    }
#ifdef XP4_TARGET
    FM_note_damage(&call->damage);
#endif
    result = xpp_osd_publish_commit();
    if (result) { FM_fail(result); return; }
    sequence = xpp_osd_publish_published_sequence();
    xpp_osd_publish_commit_frame(sequence);
    FM_stats.frames++;
    FM_OPEN_COUNT(frames);
    FM_FRAME_MS(published);
    FM_stats.last_draw_ms = FM_now_ms() - call->now_ms;
    if (!FM_hidden) {
        FM_ack_sequence = sequence;
        result = xpp_osd_publish_request_redraw();
        if (result < 0 && result != XPP_OSD_PUBLISH_MODE) FM_fail(result);
    }
    if (FM_continuous || FM_uncapped) FM_requested = 1;
}

/* A frame that changed nothing is already on screen: an unchanged retained update in the gl-api
 * contract. Acknowledge its revision now, so a presentation clock waiting on it starts (a sheet's
 * first frame leaves it where it was), and deliver after_present at the next output boundary,
 * which paces the next frame as a published one is paced. Nothing was published, so stock would
 * present nothing and no boundary would come: request the redraw that brings one. */
static void FM_present_unchanged(void)
{
    int result;
    if (FM_hidden) return;
    FM_FRAME_MS(shown);
    if (FM_view.presented) FM_view.presented(FM_view.context);
    FM_unchanged_presented = 1;
    result = xpp_osd_publish_request_redraw();
    if (result < 0 && result != XPP_OSD_PUBLISH_MODE) FM_fail(result);
}

static void FM_run_frame(void)
{
    struct FM_RenderCall call = {0};
    int result;
    __sync_lock_release(&FM_frame_queued);
    if (FM_state != FM_GL_RUNNING) return;
    FM_OPEN_COUNT(run_calls);
#ifdef XP4_TARGET
    if (FM_deferred) FM_OPEN_COUNT(deferred_runs);
#endif
    if (FM_deferred) { FM_requested = 1; return; }
    if (!FM_hidden && FM_ack_sequence) {
        FM_requested = 1;
        FM_deferred = 1;
        return;
    }
    if (!__sync_lock_test_and_set(&FM_requested, 0)) return;
    call.now_ms = FM_now_ms();
#ifdef XP4_TARGET
    if (!xpp_gl_open_record.first_frame_ms) xpp_gl_open_record.first_frame_ms = call.now_ms;
#endif
    FM_OPEN_COUNT(frames_started);
#ifdef XP4_TARGET
    xpp_gl_frame_ms_record.start = call.now_ms;
#endif
    if (FM_view.frame_event) FM_view.frame_event(FM_view.context, FM_GL_SUBMIT);
    result = FM_session_run(FM_render_context, &call);
    FM_FRAME_MS(rendered);
    if (result) { FM_fail(result); return; }
    if (!call.prepared) return;
    if (!call.rendered) {
        if (FM_view.frame_event) FM_view.frame_event(FM_view.context, FM_GL_EMPTY_FRAME);
        FM_present_unchanged();
    } else {
        FM_publish_render(&call);
        if (FM_state != FM_GL_FAILED) {
            if (FM_view.frame_event) {
                FM_view.frame_event(FM_view.context, FM_GL_GPU_DONE);
                FM_view.frame_event(FM_view.context, FM_GL_EXPORT_DONE);
            }
        }
    }
    if (FM_requested) FM_schedule_frame();
}

/* Display acknowledgement. A copied sequence is not yet on the panel: the
 * stock display commit takes the buffer at the next frame event and a later
 * frame boundary follows (xpp-osd-publish records both from the stock
 * callbacks). The output observer runs right after the copy, so wait here on
 * the UI task, in bounded native delays, for that boundary. A sequence that
 * does not arrive in time (no LCD frames, output switched, display asleep) is
 * counted as a timeout and released unconfirmed so the UI cannot stall.
 * A target that sets xpp_gl_ack_deferred (xpp-gl-ack-deferred) never sleeps:
 * the unacknowledged frame is rechecked at each later present, bounded by the
 * same count, and the next frame waits for it. */
#define FM_ACK_WAIT_REQUEST 1       /* native delay request; observed ~18 ms */
#define FM_ACK_WAIT_STEPS 6u
extern int dispatch_delay_request(int request);
volatile unsigned int xpp_gl_ack_timeout_record;
volatile unsigned int xpp_gl_ack_wait_steps_record;

#ifdef XP4_TARGET
extern const unsigned int xpp_gl_ack_deferred;
#endif

static void xpp_gl_acknowledge(unsigned int copied_sequence)
{
    unsigned int step, shown;
    if (FM_hidden || !FM_sequence_reached(copied_sequence, FM_ack_sequence)) return;
#ifdef XP4_TARGET
    if (!FM_ack_waits) FM_FRAME_MS(copied);
    if (xpp_gl_ack_deferred) {
        /* Never sleep on the UI task. The output observer runs at every present,
         * so each later present rechecks; a requested redraw guarantees one. A
         * new frame is held back until this one is shown or times out. */
        step = FM_ack_waits;
        shown = xpp_osd_publish_acknowledged_sequence();
        if (!FM_sequence_reached(shown, FM_ack_sequence)) {
            if (step < FM_ACK_WAIT_STEPS) {
                FM_ack_waits = step + 1u;
                (void)xpp_osd_publish_request_redraw();
                return;
            }
            ++xpp_gl_ack_timeout_record;
        }
        FM_ack_waits = 0;
    } else
#endif
    for (step = 0;; ++step) {
        shown = xpp_osd_publish_acknowledged_sequence();
        if (FM_sequence_reached(shown, FM_ack_sequence)) break;
        if (step == FM_ACK_WAIT_STEPS) { ++xpp_gl_ack_timeout_record; break; }
        (void)dispatch_delay_request(FM_ACK_WAIT_REQUEST);
        if (FM_hidden) return;
    }
    xpp_gl_ack_wait_steps_record += step;
    FM_FRAME_MS(shown);
    FM_ack_sequence = 0;
    ++FM_stats.flips;
    FM_OPEN_COUNT(flips);
    ++xpp_gl_ack_count_record;
    xpp_gl_ack_sequence_record = copied_sequence;
    FM_stats.shown_fps = FM_stats.fps;
    if (FM_view.presented) FM_view.presented(FM_view.context);
    if (FM_view.after_present) FM_view.after_present(FM_view.context);
}

static void FM_run_output(void)
{
    unsigned int mode, sequence, output_calls, copies;
    __sync_lock_release(&FM_output_queued);
    if (!__sync_lock_test_and_set(&FM_output_pending, 0)) return;
    __sync_synchronize();
    mode = FM_output_mode;
    sequence = FM_output_sequence;
    output_calls = FM_output_calls;
    copies = FM_output_copy_count;
    if (FM_view.frame_event) FM_view.frame_event(FM_view.context, FM_GL_OUTPUT_BOUNDARY);
    xpp_gl_acknowledge(sequence);
    if (__sync_lock_test_and_set(&FM_unchanged_presented, 0) && !FM_hidden &&
        FM_view.after_present)
        FM_view.after_present(FM_view.context);
    if (FM_output_observer) FM_output_observer(mode, sequence, output_calls, copies);
    if (FM_deferred) {
        FM_OPEN_COUNT(output_retries);
        FM_deferred = 0;
        FM_requested = 1;
    }
    if (FM_continuous) FM_requested = 1;
    if (FM_requested) FM_schedule_frame();
    if (FM_output_pending) FM_schedule_output();
}

int FM_GLDisplay_open(struct FM_GLDisplay *display, const struct FM_GLView *view,
                      const struct FM_GLContextConfig *config,
                      const struct FM_GLDisplayStorage *storage, int hidden)
{
    int result;
    if (!display || !view || !view->draw || !config ||
        display->session_state != FM_GL_CLOSED) return XPP_GL_SESSION_STATE;
    FM_active_display = display;
    display->session.view = *view;
    display->session.config = *config;
    (void)storage;
    FM_view = *view;
    FM_set_state(FM_GL_OPENING);
    FM_hidden = 1;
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
    result = FM_session_op(FM_OP_CREATE, 0, 0);
    if (!result) result = FM_session_run(FM_create_context, &FM_session);
    if (result) {
        FM_fail(result);
        (void)FM_session_op(FM_OP_DESTROY, 0, 0);
        return result;
    }
    FM_stats.depth_bits = 0;
    FM_set_state(FM_GL_RUNNING);
    FM_released = 0;
    ++xpp_gl_open_count_record;
    if (FM_view.initialized) FM_view.initialized(FM_view.context);
    return hidden ? 0 : FM_GLDisplay_show(display);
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
    FM_hidden = 0;
    display->gl_visible = 1;
    ++xpp_gl_show_count_record;
#ifdef XP4_TARGET
    xpp_gl_open_record.show_ms = FM_now_ms();
    xpp_gl_open_record.first_frame_ms = 0;
    xpp_gl_open_record.request_calls = xpp_gl_open_record.run_calls =
        xpp_gl_open_record.deferred_runs = xpp_gl_open_record.deferred_requests =
        xpp_gl_open_record.holds = xpp_gl_open_record.frames_started =
        xpp_gl_open_record.output_retries = xpp_gl_open_record.frames =
        xpp_gl_open_record.flips = 0;
#endif
    xpp_osd_publish_set_active(1);
    if (xpp_osd_publish_published_sequence()) {
        FM_ack_sequence = xpp_osd_publish_published_sequence();
        if (xpp_osd_publish_request_redraw() < 0) FM_fail(XPP_GL_SESSION_STATE);
    } else FM_GLDisplay_requestFrame(display);
    return 0;
}

void FM_GLDisplay_hide(struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || FM_state != FM_GL_RUNNING || FM_hidden) return;
    FM_hidden = 1;
    display->gl_visible = 0;
    ++xpp_gl_hide_count_record;
    FM_ack_sequence = 0;
    FM_unchanged_presented = 0;
#ifdef XP4_TARGET
    FM_ack_waits = 0;
#endif
    xpp_osd_publish_set_active(0);
    (void)xpp_osd_publish_request_redraw();
}

int FM_GLDisplay_hidden(const struct FM_GLDisplay *display)
{
    return !display || !display->gl_visible;
}

void FM_GLDisplay_close(struct FM_GLDisplay *display)
{
    int result = 0;
    if (!display || display != FM_active_display) return;
    if (FM_state == FM_GL_CLOSED && FM_released) return;
    FM_set_state(FM_GL_CLOSING);
    FM_hidden = 1;
    display->gl_visible = 0;
    FM_requested = 0;
    FM_deferred = 0;
    FM_ack_sequence = 0;
    FM_unchanged_presented = 0;
#ifdef XP4_TARGET
    FM_ack_waits = 0;
#endif
    xpp_osd_publish_set_active(0);
    (void)xpp_osd_publish_request_redraw();
    if (FM_session.context && FM_view.destroy)
        result = FM_session_run(FM_destroy_context, 0);
    if (!result) result = FM_session_op(FM_OP_DESTROY, 0, 0);
    if (result) {
        FM_fail(result);
        return;
    }
    memset(&FM_view, 0, sizeof FM_view);
    memset(&FM_session, 0, sizeof FM_session);
    memset(&display->session, 0, sizeof display->session);
    FM_set_state(FM_GL_CLOSED);
    FM_released = 1;
    display->released = 1;
    ++xpp_gl_close_count_record;
}

enum FM_GLDisplayState FM_GLDisplay_state(const struct FM_GLDisplay *display)
{
    return display ? display->session_state : FM_GL_CLOSED;
}

int FM_GLDisplay_released(const struct FM_GLDisplay *display)
{
    return !display || display != FM_active_display || display->released != 0;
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
    FM_OPEN_COUNT(request_calls);
#ifdef XP4_TARGET
    if (XP4_GL_SCANOUT_FRAMES && !FM_hidden && xpp_osd_publish_scanout_report_overdue())
        (void)xpp_osd_publish_request_redraw();
#endif
    FM_requested = 1;
    FM_schedule_frame();
}

#ifdef XP4_TARGET
/* A hidden session has no stock output pass. The warm-up's timer calls this to release a held
 * frame the way the stock output pass does for a visible page. */
void FM_GLDisplay_pumpHidden(struct FM_GLDisplay *display)
{
    if (!display || display != FM_active_display || FM_state != FM_GL_RUNNING || !FM_hidden) return;
    if (FM_deferred) {
        FM_deferred = 0;
        FM_requested = 1;
    }
    if (FM_requested) FM_schedule_frame();
}
#endif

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
