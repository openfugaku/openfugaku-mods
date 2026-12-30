/* The Focal host on X-Processor Pro. The UI task owns layout, native font
 * calls, the private EGL session and copied-frame notification. */
#include "target/fm_focal_host_compile.h"
#include "../include/target/fm_focal_host_panel.h"
#include "../include/target/fm_focal_host_provider.h"
#include "target/fm_focal_host_frame_pacer.h"
#include "../include/fm_focal_host_limits.h"
#include "focal_layer_layout.h"
#include "api.h"
#include "fm_hook.h"
#include "fm_xpp_graphics_lease.h"
#include "x70_lifetime.h"
#include "fm_input.h"
#include "x70_menu.h"
#include "x70_spare_memory.h"
#include "fm_task_stack.h"
#include "x70_uilib_callback.h"
#include "xpp_gl.h"
#include <limits.h>

/* xpp_menu_entries.h needs a mod's menu target header. */
extern int xpp_menu_post_key(unsigned int code);
extern unsigned int focal_font_active_handle;
extern int dispatch_delay_request(int request);
extern volatile unsigned char ui_mode;
extern volatile unsigned char ui_language_setting;

static unsigned int FM_last_output_calls;

/* The modes whose panel reports the runtime may read: REC and set-up, where
 * Focal's own screens take touch, and PLAY, where the playback page does.
 * The mode alone captures nothing: capture starts only while a Focal page or
 * overlay holds FM_FocalHost_touchOpen (in PLAY, only the playback page), and every
 * reader in touch/touch.c returns at once while none does. */
int FM_FocalHostPanel_mode(void)
{
    return ui_mode == 3u || ui_mode == 4u || ui_mode == 5u;
}

/* The frame step that reads a touch runs in a post (step_post.c). */
void FM_FocalHostPanel_touchTaken(void) { x70_menu_post_is_input(); }

/* The stock report is already in screen pixels here. */
void FM_FocalHostPanel_toScreen(unsigned short *x, unsigned short *y) { (void)x; (void)y; }
/* Stock's touch task runs in every mode a page can open in. */
void FM_FocalHostPanel_opened(void) { }
void FM_FocalHostPanel_closed(void) { }

/* 1u << FM_FOCAL_CAPABILITY_WAKE_AFTER is missing: deadlines are noticed at
 * the next output pass or key. */
uint32_t FM_FocalHostProvider_capabilities(void)
{
    return 1u << FM_FOCAL_CAPABILITY_GPU_LAYER | 1u << FM_FOCAL_CAPABILITY_OUTPUTS |
        1u << FM_FOCAL_CAPABILITY_OVERLAYS | 1u << FM_FOCAL_CAPABILITY_RECLAIM;
}

int FM_FocalHostProvider_admit(const struct FM_FocalPage *page) { (void)page; return 0; }

int FM_FocalHostProvider_prepareStorage(unsigned int width, unsigned int height)
{
    return width && height ? 0 : FM_FOCAL_ERROR_SPARE_MEMORY;
}

/* Storage placement (docs: lib/focal-host/README.md, "X-T20 storage").
 * Stock's newlib heap can grow only about 1.4 MB, and Focal's buffers are
 * 1.38 MB, so the atlas pixels (512 KiB) live in leases from the graphics
 * pool. The pool is mapped Normal non-cacheable and shareable, so only
 * buffers with no atomic words and no CPU-hot access go there; the toolkit,
 * Clay layout memory and render storage (atomics, task stacks, per-frame
 * pointer chasing) stay in the cached heap. The page calls admit PLAY too:
 * a page provider can own the playback screen (lib/xpp-gl, FM_XppGL_playbackPage),
 * and a lease taken in REC may be given back after PLAY was entered. */
enum { XT20_LEASES = 4 };
struct xt20_lease {
    void *volatile storage;
    unsigned int epoch;
    /* A release the guards refused: retried at the next frame step. */
    volatile unsigned int refused;
};
static struct xt20_lease xt20_leases[XT20_LEASES];
/* Counters for emulator tests and service reads. */
volatile unsigned int FM_FocalHostXpp_reserveBytes[7];
volatile unsigned int FM_FocalHostXpp_leaseFailures, FM_FocalHostXpp_leaseRefusals;
volatile unsigned int FM_FocalHostXpp_leasesHeld;
volatile unsigned int FM_FocalHostXpp_faultNextLeases;
/* The UI allocator's small blocks stay on the heap: count and sizes. */
volatile unsigned int FM_FocalHostXpp_allocCalls, FM_FocalHostXpp_allocBytes, FM_FocalHostXpp_allocMax;
/* Heap refusals (service reads after a stock-menu fallback with error 104):
 * count, then the last refused buffer (index, or 7 for the UI allocator),
 * its size and the time. */
volatile unsigned int FM_FocalHostXpp_heapRefusals[4];

/* Emulator tests: refuse the next this many toolkit and layout buffers. */
volatile unsigned int FM_FocalHostXpp_faultNextHeap;

static void *xt20_heap_allocate(unsigned int buffer, unsigned int bytes)
{
    void *block;
    if (FM_FocalHostXpp_faultNextHeap && buffer <= FM_FOCAL_BUFFER_LAYOUT) {
        --FM_FocalHostXpp_faultNextHeap;
        block = 0;
    } else {
        block = x70_malloc(bytes);
    }
    if (!block) {
        FM_FocalHostXpp_heapRefusals[1] = buffer;
        FM_FocalHostXpp_heapRefusals[2] = bytes;
        FM_FocalHostXpp_heapRefusals[3] = FM_FocalHost_timestampMs();
        ++FM_FocalHostXpp_heapRefusals[0];
    }
    return block;
}

/* Largest block first. The layer layout (Clay) memory is the largest heap
 * buffer of an open (474,560 bytes at 640 elements) and is reserved last, after
 * the render storage and the toolkit. On a fragmented heap those two can take
 * the only hole that would have held it (camera, Gen 38: 614 KB hole, 443 KB at
 * the top, Clay refused). So the first render-storage or toolkit reservation of
 * an open reserves the layout block before itself and parks it until the
 * toolkit asks for it. A parked block that no toolkit takes goes back to the
 * heap with the next release while no toolkit exists (a failed open). */
static void *xt20_parked_layout;
static unsigned int xt20_parked_bytes;
/* Parked, handed to the toolkit, returned unused. */
volatile unsigned int FM_FocalHostXpp_layoutParked[3];

static void xt20_park_layout(void)
{
    unsigned int bytes;
    if (xt20_parked_layout || FM_FocalHost__toolkitLive()) return;
    bytes = Focal_LayerLayout_memorySize(FM_FOCAL_ELEMENTS);
    if (!bytes) return;
    xt20_parked_layout = xt20_heap_allocate(FM_FOCAL_BUFFER_LAYOUT, bytes);
    if (!xt20_parked_layout) return;
    xt20_parked_bytes = bytes;
    ++FM_FocalHostXpp_layoutParked[0];
}

static void *xt20_take_layout(unsigned int bytes)
{
    void *block = xt20_parked_layout;
    if (!block || bytes > xt20_parked_bytes) return 0;
    xt20_parked_layout = 0;
    ++FM_FocalHostXpp_layoutParked[1];
    return block;
}

static void xt20_drop_parked_layout(void)
{
    if (!xt20_parked_layout || FM_FocalHost__toolkitLive()) return;
    x70_free(xt20_parked_layout);
    xt20_parked_layout = 0;
    ++FM_FocalHostXpp_layoutParked[2];
}

static int xt20_release_attempt(struct xt20_lease *lease)
{
    void *storage = lease->storage;
    /* A pool that was reset since the lease belongs to stock again: forget the
     * handle without releasing it. */
    if (lease->epoch != FM_XppGraphics_poolEpoch() ||
        !FM_XppGraphics_releasePage(storage)) {
        lease->refused = 0;
        lease->epoch = 0;
        __atomic_store_n(&lease->storage, (void *)0, __ATOMIC_RELEASE);
        __atomic_fetch_sub(&FM_FocalHostXpp_leasesHeld, 1u, __ATOMIC_RELAXED);
        return 0;
    }
    if (!lease->refused) ++FM_FocalHostXpp_leaseRefusals;
    lease->refused = 1;
    return 1;
}

static void xt20_retry_releases(void)
{
    unsigned int i;
    for (i = 0; i < XT20_LEASES; ++i)
        if (xt20_leases[i].storage && xt20_leases[i].refused)
            (void)xt20_release_attempt(&xt20_leases[i]);
}

/* A frame of a long list can take longer than one display period here, and each
 * one brings its own boundary (camera/gl/renderer.c, frame_event). */
static int focal_shown(void) { return !FM_FocalHost_failed() && !FM_FocalHost_givenToStock(); }
static const struct FM_FocalHostPacer pacer = {100u, focal_shown};

void FM_FocalHostProvider_maintain(void)
{
    xt20_retry_releases();
    FM_FocalHostPacer_step(&pacer);
}

/* A refused release is retried by a frame step, and with the page closed no
 * step is scheduled: ask for one when stock is back in a mode that allows it. */
static int xt20_lease_refused_pending(void)
{
    unsigned int i;
    for (i = 0; i < XT20_LEASES; ++i)
        if (xt20_leases[i].storage && xt20_leases[i].refused) return 1;
    return 0;
}

static void *xt20_lease_reserve(unsigned int bytes, unsigned int alignment)
{
    unsigned int i;
    void *storage;
    xt20_retry_releases();
    if (FM_FocalHostXpp_faultNextLeases) {
        --FM_FocalHostXpp_faultNextLeases;
        ++FM_FocalHostXpp_leaseFailures;
        return 0;
    }
    for (i = 0; i < XT20_LEASES; ++i)
        if (!xt20_leases[i].storage) break;
    if (i == XT20_LEASES) { ++FM_FocalHostXpp_leaseFailures; return 0; }
    /* The epoch is read before the lease: a reset in between leaves the
     * lease with a stale epoch and it is forgotten, never released. */
    xt20_leases[i].epoch = FM_XppGraphics_poolEpoch();
    xt20_leases[i].refused = 0;
    storage = FM_XppGraphics_reservePageHigh(bytes, alignment < 64u ? 64u : alignment);
    if (!storage) { ++FM_FocalHostXpp_leaseFailures; return 0; }
    __atomic_store_n(&xt20_leases[i].storage, storage, __ATOMIC_RELEASE);
    __atomic_fetch_add(&FM_FocalHostXpp_leasesHeld, 1u, __ATOMIC_RELAXED);
    return storage;
}

static struct xt20_lease *xt20_lease_find(const void *storage)
{
    unsigned int i;
    for (i = 0; i < XT20_LEASES; ++i)
        if (xt20_leases[i].storage == storage) return &xt20_leases[i];
    return 0;
}

void *FM_FocalHostProvider_reserve(enum FM_FocalBuffer buffer,
                                    unsigned int bytes, unsigned int alignment)
{
    if ((unsigned int)buffer < 7u) FM_FocalHostXpp_reserveBytes[buffer] = bytes;
    void *block;
    if (buffer == FM_FOCAL_BUFFER_GLYPH_PAGES)
        return xt20_lease_reserve(bytes, alignment);
    if (buffer == FM_FOCAL_BUFFER_RENDER_STORAGE || buffer == FM_FOCAL_BUFFER_TOOLKIT)
        xt20_park_layout();
    if (buffer == FM_FOCAL_BUFFER_LAYOUT && (block = xt20_take_layout(bytes)))
        return block;
    block = xt20_heap_allocate((unsigned int)buffer, bytes);
    /* A refused render-storage or toolkit reservation took no layout block:
     * give the parked one back now, or a failed open leaves it held until an
     * open happens to take it again. A retry re-parks before its own attempt. */
    if (!block && (buffer == FM_FOCAL_BUFFER_RENDER_STORAGE ||
                   buffer == FM_FOCAL_BUFFER_TOOLKIT))
        xt20_drop_parked_layout();
    return block;
}

/* A leased block goes back to the pool in a mode stock allows; a refusal keeps
 * the handle and the next frame step retries. Mod code never waits for it. */
void FM_FocalHostProvider_release(void *storage)
{
    struct xt20_lease *lease;
    if (!storage) return;
    lease = xt20_lease_find(storage);
    if (!lease) x70_free(storage);
    else (void)xt20_release_attempt(lease);
    xt20_drop_parked_layout();
}

void FM_FocalHostProvider_runOnStack(void *stack_top,
                                      void (*function)(void *), void *context)
{
    FM_Tasks_callOnStack(stack_top, function, context);
}

void *FM_FocalHostProvider_allocate(unsigned int bytes)
{
    ++FM_FocalHostXpp_allocCalls;
    FM_FocalHostXpp_allocBytes += bytes;
    if (bytes > FM_FocalHostXpp_allocMax) FM_FocalHostXpp_allocMax = bytes;
    return xt20_heap_allocate(7u, bytes);
}
void FM_FocalHostProvider_free(void *block) { x70_free(block); }

int FM_FocalHostProvider_hold(int (*stop)(void *), void *context)
{
    return x70_lifetime_hold(stop, context) > 0 ? 1 : -1;
}

void FM_FocalHostProvider_hidden(void) { }
void FM_FocalHostProvider_firstFrame(void) { }
void FM_FocalHostProvider_text(const char *text, unsigned int value)
{
    (void)text;
    (void)value;
}

int FM_FocalHostProvider_stopping(void) { return x70_lifetime_stopping(); }

/* The output is the lower-left part of a padded target. */
int FM_FocalHostProvider_renderViewport(unsigned short *width, unsigned short *height)
{
    xpp_gl_render_viewport(width, height);
    return 0;
}

void FM_FocalHostProvider_displayStorage(struct FM_GLContextConfig *config,
                                          struct FM_GLDisplayStorage *storage)
{
    (void)config;
    (void)storage;
}

int FM_FocalHost_fontReady(void)
{
    const unsigned int *handle = (const unsigned int *)(unsigned long)focal_font_active_handle;
    return handle && handle[3] == 4u;
}

unsigned int FM_FocalHost_timestampMs(void)
{
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    return (unsigned int)milliseconds;
}

void FM_FocalHost_wait(unsigned int ticks)
{
    if (ticks > (unsigned int)(INT_MAX / 10)) ticks = INT_MAX / 10;
    (void)dispatch_delay_request((int)(ticks * 10u));
}

int FM_FocalHostProvider_post(void (*callback)(void)) { return x70_menu_post(callback); }
int FM_FocalHostProvider_wakeAfter(unsigned int ms, void (*wake)(void)) { (void)ms; (void)wake; return -1; }
int FM_FocalHostProvider_stepDeadline(unsigned int ms, void (*check)(void)) { (void)ms; (void)check; return -1; }
int FM_FocalHostProvider_layoutStops(void) { return 0; }
/* The glyph job rasterizes with stock's native font engine, which uilib owns:
 * stock configures the font and expands glyphs there. Run on the UI task, the
 * job reconfigured the font under a preempted (or, on the other core, a
 * concurrent) stock text draw, which then read a NULL glyph source and
 * aborted in uilib. Posted to uilib, as the X70 posts it to UILIB, the job runs
 * between stock's draws. */
int FM_FocalHostProvider_postGlyphJob(void (*job)(void)) { return x70_uilib_post(job); }

int FM_FocalHostProvider_show(struct FM_GLDisplay *display) { return FM_GLDisplay_show(display); }
void FM_FocalHostProvider_hide(struct FM_GLDisplay *display) { FM_FocalHostPacer_stop(); FM_GLDisplay_hide(display); }
void FM_FocalHostProvider_close(struct FM_GLDisplay *display) { FM_FocalHostPacer_stop(); FM_GLDisplay_close(display); }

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

/* lib/menu/xpp pairs a taken press with its repeats and release before the
 * runtime filter sees them, so stock has no held-key flag to clear. */
void FM_FocalHostProvider_keyReleased(unsigned int key) { (void)key; }
int FM_FocalHostProvider_injectKey(unsigned int code) { return xpp_menu_post_key(code) ? -1 : 0; }

int FM_FocalHostProvider_shooting(void)
{
    return ui_mode == XPP_UI_MODE_REC && x70_menu_rec_without_active_menu();
}
/* The LCD and the viewfinder record nothing, and Focal draws on no other. */
int FM_FocalHostProvider_outputRecorded(void) { return 0; }

int FM_FocalHost_outputSize(unsigned int *width, unsigned int *height)
{
    if (!width || !height) return 0;
    const int evf = FM_xpp_window_panel() == FM_XPP_PANEL_EVF;
    *width = evf ? XPP_GL_EVF_LOGICAL_WIDTH : XPP_GL_LCD_WIDTH;
    *height = evf ? XPP_GL_EVF_LOGICAL_HEIGHT : XPP_GL_LCD_HEIGHT;
    return 1;
}

enum FM_FocalDisplayOwner FM_FocalHostProvider_output(enum FM_FocalDisplayReason *reason,
                                                     uint32_t *facts)
{
    const unsigned int panel = FM_xpp_window_panel();
    (void)reason;
    *facts = panel;
    return panel == FM_XPP_PANEL_EVF ? FM_FOCAL_DISPLAY_EVF : FM_FOCAL_DISPLAY_LCD;
}

static void output_pass(unsigned int mode, unsigned int copied_sequence,
                        unsigned int output_calls, unsigned int copy_count)
{
    (void)copied_sequence;
    (void)copy_count;
    if (xt20_lease_refused_pending() && FM_FocalHostPanel_mode())
        FM_FocalHost_schedule();
    if (output_calls != FM_last_output_calls) {
        FM_last_output_calls = output_calls;
        FM_FocalHost_stockFrame();
    }
    (void)mode;
    FM_FocalHost_outputBoundary();
    FM_FocalHostPacer_pass(&pacer);
}

static void settings_forwarded(unsigned int key, unsigned int operation,
                               unsigned int phase, int consumed)
{
    (void)key;
    (void)operation;
    if (phase == X70_MENU_KEY_PRESS && !consumed)
        FM_FocalHost_settingsApplied();
}

void FM_FocalHostProvider_layoutScope(int open) { (void)open; }
int FM_FocalHostProvider_observe(void)
{
    if (FM_Input_keyFilterResultRegister(settings_forwarded))
        return FM_FOCAL_ERROR_SETTINGS_OBSERVER_REGISTER;
    xpp_gl_set_output_observer(output_pass);
    return 0;
}

/* An action sound stands in for the input sound of its own event, which follows
 * at once. A touched value has no input sound: its mark must not reach the next
 * key. */
#define ACTION_SOUND_EVENT_MS 100u
static unsigned char FM_FocalHost_actionSoundPlayed;
static unsigned int FM_FocalHost_actionSoundMs;

/* Focalized UI calls this only after it consumes a semantic navigation or
 * activation event. Operation 9 keeps stock's sound, mode and state guards. */
void FM_FocalHost_inputSound(void)
{
    /* The event already played its own sound, which stock plays alone. */
    const int played = FM_FocalHost_actionSoundPlayed &&
        FM_FocalHost_timestampMs() - FM_FocalHost_actionSoundMs < ACTION_SOUND_EVENT_MS;
    FM_FocalHost_actionSoundPlayed = 0;
    if (!played) (void)ui_request_system_beep(9);
}

void FM_FocalHost_actionSound(unsigned int operation)
{
    (void)ui_request_system_beep(operation);
    FM_FocalHost_actionSoundPlayed = 1;
    FM_FocalHost_actionSoundMs = FM_FocalHost_timestampMs();
}

/* Stock's language byte is a zero-based ordinal; keep readiness independent. */
unsigned int FM_FocalHost_language(void)
{
    unsigned int language = ui_language_setting;
    return language <= 34u ? language + 1u : 0u;
}

/* This stock publisher runs after the caller's SYS_SETPARAM apply path. Keep
 * the key-result heuristic above until event coverage is proven, and limit the
 * observer to REC and REC setup. */
int settings_publish_hook(unsigned int *args)
{
    (void)args;
    if (ui_mode == 3u || ui_mode == 5u) FM_FocalHost_settingsApplied();
    return 0;
}

FM_HOOK_ENTRY_ARGS(ui_setp_publish_after_apply, settings_publish_hook);
