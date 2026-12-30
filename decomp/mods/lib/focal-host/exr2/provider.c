/* The Focal host on EXR II: stock's UI task and clock, VGLIB's priority while
 * the GL layer is shown, lib/input's key filters and stock's held-key flag. */
#include "target/fm_focal_host_compile.h"
#include "../include/target/fm_focal_host_provider.h"
#include "include/fm_focal_arena.h"
#include "focal_host_target_facts.generated.h"
#include "focal_host_stock_settings.generated.h"
#include "api.h"
#include "ui/render/ov48b_state.h"
#include "fm_elapsed.h"
#include "fm_input.h"
#include "fm_log.h"
#include "fm_startup.h"
#include "fm_work.h"
#include "x70_compositor.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_menu_setup.h"
#include "x70_mod_settings.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"
#include "x70_timer_clock.h"
#include "fm_task_stack.h"

uint32_t FM_FocalHostProvider_capabilities(void)
{
    return 1u << FM_FOCAL_CAPABILITY_GPU_LAYER | 1u << FM_FOCAL_CAPABILITY_OUTPUTS |
        1u << FM_FOCAL_CAPABILITY_WAKE_AFTER;
}

int FM_FocalHostProvider_admit(const struct FM_FocalPage *page) { (void)page; return 0; }

/* The host's logical buffers are parts of the fixed arena. */
int FM_FocalHostProvider_prepareStorage(unsigned int width, unsigned int height)
{
    return FM_FocalArena_init(width, height);
}

void *FM_FocalHostProvider_reserve(enum FM_FocalBuffer buffer,
                                    unsigned int bytes, unsigned int alignment)
{
    (void)bytes;
    (void)alignment;
    if (FM_FocalArena_ensureBoot() < 0) return 0;
    switch (buffer) {
    case FM_FOCAL_BUFFER_TOOLKIT: return FM_FocalArena_part(FM_FOCAL_ARENA_MODEL_VIEW);
    case FM_FOCAL_BUFFER_LAYOUT: return FM_FocalArena_part(FM_FOCAL_ARENA_LAYOUT);
    case FM_FOCAL_BUFFER_HOST_STACKS: return FM_FocalArena_part(FM_FOCAL_ARENA_HOST_STACKS);
    case FM_FOCAL_BUFFER_RENDER_STORAGE: return FM_FocalArena_part(FM_FOCAL_ARENA_RENDER_STORAGE);
    case FM_FOCAL_BUFFER_GLYPH_CACHE: return FM_FocalArena_part(FM_FOCAL_ARENA_GLYPH_CACHE);
    default: break;
    }
    return 0;
}

void FM_FocalHostProvider_release(void *storage) { (void)storage; }
void FM_FocalHostProvider_maintain(void) { }

void FM_FocalHostProvider_runOnStack(void *stack_top,
                                      void (*function)(void *), void *context)
{
    FM_Tasks_callOnStack(stack_top, function, context);
}

void *FM_FocalHostProvider_allocate(unsigned int bytes) { return x70_malloc(bytes); }
void FM_FocalHostProvider_free(void *block) { x70_free(block); }

int FM_FocalHostProvider_hold(int (*stop)(void *), void *context)
{
    return x70_lifetime_hold(stop, context) > 0 ? 1 : -1;
}

void FM_FocalHostProvider_hidden(void)
{
    (void)FM_Log_write(FM_FocalHostHidden, 0,
                        (unsigned int)FM_FocalHost_displayState(), 0, 0, 0);
}

void FM_FocalHostProvider_text(const char *text, unsigned int value)
{
    FM_LOG_TEXT(text, value);
}

void FM_FocalHostProvider_firstFrame(void) { FM_Startup_firstFrameShown(); }

int FM_FocalHostProvider_stopping(void) { return x70_lifetime_stopping(); }

int FM_FocalHostProvider_renderViewport(unsigned short *width, unsigned short *height)
{
    *width = *height = 0;
    return 0;
}

void FM_FocalHostProvider_displayStorage(struct FM_GLContextConfig *config,
                                          struct FM_GLDisplayStorage *storage)
{
    (void)FM_FocalArena_displayStorage(config, storage);
}

int FM_FocalHost_fontReady(void) { return FM_FocalHost_language() != 0; }
unsigned int FM_FocalHost_timestampMs(void) { return FM_TimerClock_milliseconds(); }

void FM_FocalHost_wait(unsigned int ticks) { dispatch_delay_ticks(ticks); }
/* The frame step runs on the UI task (priority 6) in every state:
 * it owns the toolkit and the layer tree.
 * The frame clock bounds active continuations; the one-shot post adds no tick. */
int FM_FocalHostProvider_post(void (*callback)(void)) { return x70_menu_post(callback); }
/* FM_Work, not a bare stock timer: startup-phase callers may arm it. */
static void (*wake_run)(void);
static void wake_now(void) { if (wake_run) wake_run(); }
FM_WORK_DEFINE(focal_wake, wake_now, FM_PHASE_MAIN);
int FM_FocalHostProvider_wakeAfter(unsigned int ms, void (*wake)(void))
{
    wake_run = wake;
    return FM_Work_scheduleAfter(&focal_wake, ms) < 0 ? -1 : 0;
}
static void (*step_deadline_check)(void);
static void step_deadline_now(void) { if (step_deadline_check) step_deadline_check(); }
FM_WORK_DEFINE(focal_step_deadline, step_deadline_now, FM_PHASE_MAIN);
int FM_FocalHostProvider_stepDeadline(unsigned int ms, void (*check)(void))
{
    step_deadline_check = check;
    return FM_Work_scheduleAfter(&focal_step_deadline, ms) < 0 ? -1 : 0;
}
/* The key scanner's record of the full press: it is down there before stock's
 * event for it is in the UI task's queue. It stays down through a burst, whose
 * display goes on, so a press answers once: the next step is queued behind
 * its event. */
int FM_FocalHostProvider_layoutStops(void)
{
    static int seen;
    const int seen_before = seen;
    seen = *(volatile unsigned char *)FM_FOCAL_FULL_PRESS_DOWN_ADDRESS;
    return seen && !seen_before && !FM_FocalHost_displayHidden();
}
int FM_FocalHostProvider_postGlyphJob(void (*job)(void))
{
    return x70_screen_overlay_post(job);
}

/* Target scheduling policy raises VGLIB above layout while GL is shown.
 * The checked setter takes creation priorities. */
/* Lifetime handle while VGLIB runs above stock; teardown restores it too. */
static int vglib_hold;

static int vglib_restore(void)
{
    return dispatch_configure_task_checked(FM_FOCAL_VGLIB_TASK, FM_FOCAL_VGLIB_STOCK_PRIORITY) == 0;
}
static int stop_vglib_priority(void *unused)
{
    (void)unused;
    return vglib_restore() ? 0 : X70_LIFETIME_BUSY;
}
static void vglib_raise(void)
{
    int handle;
    if (vglib_hold) return;
    handle = x70_lifetime_hold(stop_vglib_priority, 0);
    /* A refusal means teardown has started; the layer keeps stock priority. */
    if (handle <= 0) return;
    if (dispatch_configure_task_checked(FM_FOCAL_VGLIB_TASK, FM_FOCAL_VGLIB_SHOWN_PRIORITY)) {
        x70_lifetime_release(handle);
        return;
    }
    vglib_hold = handle;
}
/* Keeps the hold when restoring fails, so TEARDOWN retries it. */
static void vglib_lower(void)
{
    if (!vglib_hold || !vglib_restore()) return;
    x70_lifetime_release(vglib_hold);
    vglib_hold = 0;
}

/* The first show since the display opened draws hidden first: a show puts
 * the layer's old backing on the output, and stock's display under it was
 * gone until the first frame flipped (emulator X70 boot: 130 ms without the
 * shooting icons). A later show is laid out after it (runtime_app.c), so its
 * hidden frame is old: it shows stock's frame until the first draw, as
 * before. The wait is bounded for a frame that never comes; a show not asked
 * for again within the gap starts a new one. */
#define SHOW_DRAW_WAIT_MS 500u
#define SHOW_RETRY_GAP_MS 250u
static unsigned int show_waiting, show_wait_started_ms, show_asked_ms;

int FM_FocalHostProvider_show(struct FM_GLDisplay *display)
{
    const struct FM_GLStats *output = FM_GLDisplay_stats(display);
    int result = FM_GLDisplay_matchOutput(display), drawn;
    if (!result) {
        /* Laid out for this output first, so its first frame is whole. */
        if (FM_FocalHost_setScreenSize(output->width, output->height)) return 1;
        drawn = !output->shows && FM_FocalHost__frameDrawn();
        if (!output->shows && !drawn && FM_GLDisplay_state(display) == FM_GL_RUNNING) {
            const unsigned int now = FM_FocalHost_timestampMs();
            if (!show_waiting || FM_Elapsed_since(now, show_asked_ms) > SHOW_RETRY_GAP_MS) {
                show_waiting = 1;
                show_wait_started_ms = now;
            }
            show_asked_ms = now;
            if (!FM_Elapsed_waited(now, show_wait_started_ms, SHOW_DRAW_WAIT_MS)) {
                dispatch_delay_ticks(1);
                return 1;
            }
        }
        show_waiting = 0;
        result = FM_GLDisplay_show(display);
        if (!result) {
            vglib_raise();
            if (drawn) FM_GLDisplay_presentRetained(display);
        }
    }
    if (result > 0) dispatch_delay_ticks(1);
    return result;
}
void FM_FocalHostProvider_hide(struct FM_GLDisplay *display)
{
    FM_GLDisplay_hide(display);
    vglib_lower();
}
void FM_FocalHostProvider_close(struct FM_GLDisplay *display)
{
    FM_GLDisplay_close(display);
    vglib_lower();
}

int FM_FocalHostProvider_filter(int (*filter)(unsigned int, unsigned int, unsigned int))
{
    return FM_Input_keyFilterRegister(filter) ? FM_FOCAL_ERROR_KEY_FILTER_REGISTER : 0;
}

int FM_FocalHostProvider_filterResult(void (*observer)(unsigned int, unsigned int,
                                                        unsigned int, int))
{
    return FM_Input_keyFilterResultRegister(observer) ?
        FM_FOCAL_ERROR_KEY_RESULT_REGISTER : 0;
}

/* Stock never saw the press: its flag for the key must not stay set. */
void FM_FocalHostProvider_keyReleased(unsigned int key) { ui_setting_mode_flag_clear(key); }

/* No located way to queue a whole key of stock's. */
int FM_FocalHostProvider_injectKey(unsigned int code) { (void)code; return -1; }

/* No overlay host: Focalized UI draws the shooting display's overlays on this
 * generation (focalized-ui/overlay.h). Focal draws on the LCD and the
 * viewfinder only, which record nothing. */
int FM_FocalHostProvider_shooting(void) { return 0; }
int FM_FocalHostProvider_outputRecorded(void) { return 0; }

/* Stock menu navigation uses operation requests 9/10. Inputs retained by
 * stock (including playback and half-press) keep their native feedback. */
void FM_FocalHost_inputSound(void) { ui_request_system_beep(9); }

unsigned int FM_FocalHost_language(void)
{
    /* Screen-on can schedule the runtime while stock is still loading overlay
     * 48. Reading its catalog pointer then can block on the flashloader. */
    if (!x70_osd_code_loaded((const void *)&ov48b_resource_catalog))
        return 0;
    int language = ui_setting_get_current_profile_value_forward(FM_FOCAL_LANGUAGE_SETTING, 0);
    /* Japanese is native language zero. Readiness comes from stock's
     * selected catalog and live font, rather than the language's value. */
    if (language < 0 || !READ(ov48b_resource_catalog) ||
        !READ(ov48b_font_engine.handle) ||
        READ(ov48b_resource_selection.language) != language ||
        READ(ov48b_font_engine.language) != service_mode_to_secondary_class(language))
        return 0;
    return (unsigned int)language + 1u;
}

#define VIEWFINDER_WIDTH 1024u

/* The EXR II viewfinder: stock lays its display out for 1024 x 768 in states
 * 1 and 2 (ov48b_display_width), too large for a surface of the LCD's
 * 720 x 480; a surface as wide as the viewfinder draws on both. A switch back
 * sets state 0 (the LCD) before it moves the output to engine 1: until then
 * stock is still changing outputs. Facts: the requested state in
 * bits 0..7, engine 1's configuration word from bit 8. */
enum FM_FocalDisplayOwner FM_FocalHostProvider_output(enum FM_FocalDisplayReason *reason,
                                                     uint32_t *facts)
{
    const int state = READ(ov48b_updates.requested_state);
    const int engine1 = display_engine1_configuration_word();
    *facts = (uint32_t)(state & 0xff) | (uint32_t)engine1 << 8;
    if (FM_FOCAL_OUTPUT_WIDTH >= VIEWFINDER_WIDTH)
        return state == 0 ? FM_FOCAL_DISPLAY_LCD : FM_FOCAL_DISPLAY_EVF;
    if (state == 0 && engine1 == 1) return FM_FOCAL_DISPLAY_LCD;
    *reason = state == 0 ? FM_FOCAL_DISPLAY_REASON_OUTPUT_CHANGE : FM_FOCAL_DISPLAY_REASON_OUTPUT_NOT_DRAWN;
    return FM_FOCAL_DISPLAY_STOCK;
}

/* Not known in the viewfinder, nor back on the LCD (state 0) until stock's
 * first draw there makes its buffers again in the LCD's size. */
int FM_FocalHost_outputSize(unsigned int *width, unsigned int *height)
{
    return FM_FocalDisplay_owner() != FM_FOCAL_DISPLAY_STOCK &&
        x70_compositor_stock_buffer(0, 0, width, height) &&
        (FM_FOCAL_OUTPUT_WIDTH >= VIEWFINDER_WIDTH ||
         READ(ov48b_updates.requested_state) != 0 || *width == FM_FOCAL_OUTPUT_WIDTH);
}

static void settings_applied(unsigned int generation)
{
    (void)generation;
    FM_FocalHost_settingsApplied();
}

/* Setting availability repeats within a pass: rows ask it per choice. */
void FM_FocalHostProvider_layoutScope(int open)
{
    x70_mod_setting_availability_scope(open);
}

int FM_FocalHostProvider_observe(void)
{
    if (x70_settings_generation_observe(settings_applied))
        return FM_FOCAL_ERROR_SETTINGS_OBSERVER_REGISTER;
    x70_compositor_observe_frame_complete(FM_FocalHost_stockFrame);
    return 0;
}
