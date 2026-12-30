/* The Focal host on X-Processor 4. The UI task owns layout, native font calls,
 * the private EGL session and copied-frame notification. Touch is the
 * X-Processor Pro's part (../xpp/touch). */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_glyph_post.h"
#include "include/target/fm_focal_host_held_step.h"
#include "../include/target/fm_focal_host_panel.h"
#include "../include/target/fm_focal_host_provider.h"
#include "target/fm_focal_host_frame_pacer.h"
#include "../include/fm_focal_host_limits.h"
#include "gen/focal_host_xp4_target.generated.h"
#include "focal_layer_layout.h"
#include "api.h"
#include "x70mod.h"
#include "fm_graphics_pool.h"
#include "x70_lifetime.h"
#include "fm_input.h"
#include "x70_menu.h"
#include "fm_task_stack.h"
#include "xpp_gl.h"
#include <limits.h>

/* xpp_menu_entries.h needs a mod's menu target header. */
extern int xpp_menu_post_key(unsigned int code);

extern unsigned int focal_font_active_handle;
extern int dispatch_delay_request(int request);
extern volatile unsigned char ui_mode;
extern void ui_display_off_policy(void);
extern void ui_activity_reset(void);
extern void ui_idle_timer_rearm(void);

static unsigned int FM_last_output_calls;

/* The platform calls in order, for bring-up: (call id, argument). */
volatile unsigned int FM_FocalHostXp4_platformTrace[64][2];
volatile unsigned int FM_FocalHostXp4_platformTraceCount;
void FM_FocalHostXp4_trace(unsigned int id, unsigned int argument)
{
    unsigned int index = FM_FocalHostXp4_platformTraceCount++;
    if (index < 64u) { FM_FocalHostXp4_platformTrace[index][0] = id; FM_FocalHostXp4_platformTrace[index][1] = argument; }
}

/* Frames are laid out at the LCD's 720 x 480; a finer panel shows them scaled
 * to its own pixels. */
enum {
    LAYOUT_WIDTH = 720, LAYOUT_HEIGHT = 480,
    PANEL_WIDTH = FOCAL_HOST_XP4_FOCAL_PANEL_WIDTH, PANEL_HEIGHT = FOCAL_HOST_XP4_FOCAL_PANEL_HEIGHT,
};

/* 1u << FM_FOCAL_CAPABILITY_WAKE_AFTER is missing: the pacer below covers
 * stepping motion, and other deadlines wait for the next output pass or key.
 * The viewfinder is not told apart, and no overlay host is qualified. */
uint32_t FM_FocalHostProvider_capabilities(void)
{
    return 1u << FM_FOCAL_CAPABILITY_GPU_LAYER | 1u << FM_FOCAL_CAPABILITY_RECLAIM;
}

int FM_FocalHostProvider_admit(const struct FM_FocalPage *page) { (void)page; return 0; }

int FM_FocalHostProvider_prepareStorage(unsigned int width, unsigned int height)
{
    FM_FocalHostXp4_trace(1u, width);
    /* The X-T3's glyph atlas is small: fitted labels share condense levels of 4. */
    Focal_LayerLayout_fitStep = 4u;
    return width && height ? 0 : FM_FOCAL_ERROR_SPARE_MEMORY;
}

/* Where the hot set lives, for reading on the camera. Bit n of heap_mask is set when part n
 * came from stock's cached heap, clear when it is in the graphics pool (or not reserved yet:
 * bytes[n] is 0). attempts counts hot-set reservations tried on the heap; refused those it
 * turned down (the pool served them). */
enum { FM_MEM_TOOLKIT, FM_MEM_LAYOUT, FM_MEM_RENDER, FM_MEM_GLYPHS, FM_MEM_GL_STACK, FM_MEM_GLYPH_INDEX, FM_MEM_PARTS };
volatile struct {
    unsigned int heap_mask, attempts, refused;
    unsigned int bytes[FM_MEM_PARTS];
} Focalized_xt3MemRecord;

void Focalized_xt3MemRecordNote(unsigned int part, unsigned int bytes, int heap)
{
    if (part >= FM_MEM_PARTS) return;
    Focalized_xt3MemRecord.bytes[part] = bytes;
    if (heap) Focalized_xt3MemRecord.heap_mask |= 1u << part;
    else Focalized_xt3MemRecord.heap_mask &= ~(1u << part);
}

/* Reserved at late start and held for life: a retained bulk region takes it (the X-T3's), else the
 * card-loaded data region. */
static unsigned char host_stack_storage[FM_FOCAL_HOST_STACK_BYTES +
                                        FM_FOCAL_INPUT_STACK_BYTES]
    __attribute__((aligned(16))) X70_DATA_REGION_LATE(focal_host_stack);

void *FM_FocalHostProvider_reserve(enum FM_FocalBuffer buffer,
                                    unsigned int bytes, unsigned int alignment)
{
    void *storage;
    (void)alignment;
    /* The host stacks are reserved once at late start and held for life (host_stack_storage).
     * Every other buffer is a large x70_malloc block, which comes from
     * the mods' reservation in the stock graphics pool (FM_FocalHost_outputSize holds the
     * runtime back until the reservation exists), held for life as well. */
    if (buffer == FM_FOCAL_BUFFER_HOST_STACKS) {
        storage = bytes <= sizeof host_stack_storage ? host_stack_storage : 0;
    } else {
        /* The CPU-hot buffers (toolkit, layout, render storage) are read and written word by
         * word on every key: from stock's cached heap while it has room (admission in
         * lib/memory/xp4/pool-heap), else from the uncached pool. The reservation is made
         * once, on the UI task, and held for the session. The glyph index is searched for every
         * character a page measures or draws, so it is hot too; the atlas's pixels are read when a
         * page of them goes to the GPU and stay in the pool. */
        unsigned int part = buffer == FM_FOCAL_BUFFER_TOOLKIT ? FM_MEM_TOOLKIT :
            buffer == FM_FOCAL_BUFFER_LAYOUT ? FM_MEM_LAYOUT :
            buffer == FM_FOCAL_BUFFER_RENDER_STORAGE ? FM_MEM_RENDER :
            buffer == FM_FOCAL_BUFFER_GLYPH_CACHE ? FM_MEM_GLYPH_INDEX :
            buffer == FM_FOCAL_BUFFER_GLYPH_PAGES ? FM_MEM_GLYPHS : FM_MEM_PARTS;
        int hot = (part <= FM_MEM_RENDER || part == FM_MEM_GLYPH_INDEX) && alignment <= 8u;
        storage = 0;
        if (hot) {
            ++Focalized_xt3MemRecord.attempts;
            storage = x70_malloc_stock(bytes);
            if (!storage) ++Focalized_xt3MemRecord.refused;
        }
        if (!storage) storage = x70_malloc(bytes);
        if (storage) Focalized_xt3MemRecordNote(part, bytes, hot && !FM_graphics_pool_contains(storage));
    }
    FM_FocalHostXp4_trace(0x100u + (unsigned int)buffer, bytes);
    FM_FocalHostXp4_trace(0x200u, (unsigned int)(unsigned long)storage);
    return storage;
}

void FM_FocalHostProvider_release(void *storage) { x70_free(storage); }

void FM_FocalHostProvider_runOnStack(void *stack_top,
                                      void (*function)(void *), void *context)
{
    FM_Tasks_callOnStack(stack_top, function, context);
}

/* A page's own state (its rows, Q's tiles) is read word by word on every key. x70_malloc takes
 * 4 KiB and more from the graphics pool, which the processor reads without its inner cache (about
 * 0.4 us a word on an X-T4; one change of category read 25,000 of them), so state of up to
 * STATE_BYTES asks stock's cached heap first, under the same guard as the buffers above. Pictures
 * are larger and stay in the pool. */
void *FM_FocalHostProvider_allocate(unsigned int bytes)
{
    enum { POOL_BYTES = 4096, STATE_BYTES = 16384 };
    void *block = bytes >= POOL_BYTES && bytes <= STATE_BYTES ? x70_malloc_stock(bytes) : 0;
    return block ? block : x70_malloc(bytes);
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

/* Any task: post again what found the queue full, the host's step and the glyph job. */
static void post_held(void)
{
    FM_FocalHostXp4_postHeldStep();
    FM_FocalHostXp4_glyphPostWaiting();
}

/* Set while stock owns the display after a full close: the runtime must not reopen its hidden GL
 * session until the next Focal page opens (open_hidden refuses; the depth step retries later). */
volatile unsigned char FM_FocalHostXp4_stockOwnsDisplay;
int FM_FocalHostProvider_stopping(void) { post_held(); return x70_lifetime_stopping() || FM_FocalHostXp4_stockOwnsDisplay; }

/* 0 x 0: the layer keeps its own viewport extent. */
int FM_FocalHostProvider_renderViewport(unsigned short *width, unsigned short *height)
{
    const int scaled = PANEL_WIDTH != LAYOUT_WIDTH;
    *width = scaled ? PANEL_WIDTH : 0;
    *height = scaled ? PANEL_HEIGHT : 0;
    return scaled;
}

void FM_FocalHostProvider_displayStorage(struct FM_GLContextConfig *config,
                                          struct FM_GLDisplayStorage *storage)
{
    (void)config;
    (void)storage;
}

/* The stock font lives in overlay 48, loaded by the flash loader after boot.
 * The font entry point holds zero until the overlay is in place, and the active
 * font handle is zero until stock configures its font. Nothing of ours calls the font before the marks around
 * stock's own calls are in place with it. */
int FM_FocalHost_fontReady(void)
{
    const volatile unsigned int *entry = (const volatile unsigned int *)(unsigned long)&ov48b_configure_font;
    return *entry != 0 && focal_font_active_handle != 0 && FM_FocalHostXp4_fontMarked();
}

/* Touches are read while a Focal page is open (FM_FocalHost_touchOpen), in every mode that can show one. */
int FM_FocalHostPanel_mode(void) { return 1; }

/* The stock task reports touches as the panel's pixels: on the X-T3 the four corner taps read from about (0, 23) to
 * (698, 428) in the 720x480 screen, and stock's dispatcher copies the values
 * unscaled. Only the edge clamp remains. */
void FM_FocalHostPanel_toScreen(unsigned short *x, unsigned short *y)
{
    FM_FocalHostPanel_unfold(x, y);
    if (*x >= PANEL_WIDTH) *x = PANEL_WIDTH - 1;
    if (*y >= PANEL_HEIGHT) *y = PANEL_HEIGHT - 1;
    *x = (unsigned short)((unsigned int)*x * LAYOUT_WIDTH / PANEL_WIDTH);
    *y = (unsigned short)((unsigned int)*y * LAYOUT_HEIGHT / PANEL_HEIGHT);
}

/* Stock's activity decision ignores the empty event a post leaves (its key test starts at code 1), so
 * the host makes the decision's own three calls, in its order. */
void FM_FocalHostPanel_touchTaken(void)
{
    ui_display_off_policy();
    ui_activity_reset();
    ui_idle_timer_rearm();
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

int FM_FocalHostProvider_wakeAfter(unsigned int ms, void (*wake)(void)) { (void)ms; (void)wake; return -1; }
int FM_FocalHostProvider_stepDeadline(unsigned int ms, void (*check)(void)) { (void)ms; (void)check; return -1; }
int FM_FocalHostProvider_layoutStops(void) { return 0; }
int FM_FocalHostProvider_post(void (*callback)(void))
{
    FM_FocalHostXp4_glyphPostWaiting();
    int result = FM_FocalHostXp4_postStep(callback);
    FM_FocalHostXp4_trace(3u, (unsigned int)result);
    return result;
}
/* lib/menu/xpp calls this after the ui task consumed an event, when the queue has room for a held post. */
void xpp_menu_post_drained(void) { post_held(); }

/* A refused glyph post (stock's `ui` queue full, or every post slot taken) is not an error: the job waits in
 * glyph_post.c, and the next stock-queue post, consumed event, GL frame output or stopping poll queues it again. */
int FM_FocalHostProvider_postGlyphJob(void (*job)(void)) { FM_FocalHostXp4_glyphPost(job); return 0; }

int FM_FocalHostProvider_show(struct FM_GLDisplay *display) { FM_FocalHostXp4_trace(2u, 0); return FM_GLDisplay_show(display); }
void FM_FocalHostProvider_hide(struct FM_GLDisplay *display) { FM_FocalHostPacer_stop(); FM_GLDisplay_hide(display); }
void FM_FocalHostProvider_close(struct FM_GLDisplay *display) { FM_FocalHostPacer_stop(); FM_GLDisplay_close(display); }

/* The native-clock millisecond and code of the latest press the runtime filter saw, for timing
 * a key against xpp_gl_frame_ms_record on the camera. */
volatile struct { unsigned int ms, key; } FM_FocalHostXp4_keyPressRecord;
static int (*FM_runtime_filter)(unsigned int, unsigned int, unsigned int);

static int timed_filter(unsigned int key, unsigned int argument, unsigned int phase)
{
    if (phase == X70_MENU_KEY_PRESS && key < 0x8000u) {
        FM_FocalHostXp4_keyPressRecord.ms = FM_FocalHost_timestampMs();
        FM_FocalHostXp4_keyPressRecord.key = key;
    }
    return FM_runtime_filter(key, argument, phase);
}

int FM_FocalHostProvider_filter(int (*filter)(unsigned int, unsigned int, unsigned int))
{
    FM_FocalHostXp4_trace(5u, 0);
    FM_runtime_filter = filter;
    return FM_Input_keyFilterRegister(timed_filter) ? FM_FOCAL_ERROR_KEY_FILTER_REGISTER : 0;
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

int FM_FocalHostProvider_shooting(void) { return 0; }
int FM_FocalHostProvider_outputRecorded(void) { return 0; }

int FM_FocalHost_outputSize(unsigned int *width, unsigned int *height)
{
    FM_FocalHostXp4_trace(4u, 0);
    if (!width || !height) return 0;
    /* Not yet, not an error: no buffer is reserved, the filter leaves keys to stock and the step
     * asks again, until the graphics-pool reservation exists (it fails only while the stock
     * allocator is busy or the caller is not a task). Nothing allocates before it. */
    if (!FM_graphics_pool_ready()) return 0;
    *width = 720u;
    *height = 480u;
    return 1;
}

enum FM_FocalDisplayOwner FM_FocalHostProvider_output(enum FM_FocalDisplayReason *reason,
                                                     uint32_t *facts)
{
    (void)reason;
    *facts = 0;
    return FM_FOCAL_DISPLAY_LCD;
}

static int focal_shown(void)
{
    return !FM_FocalHostXp4_stockOwnsDisplay && !FM_FocalHost_failed() && !FM_FocalHost_givenToStock();
}
static const struct FM_FocalHostPacer pacer = {33u, focal_shown};

static void output_pass(unsigned int mode, unsigned int copied_sequence,
                        unsigned int output_calls, unsigned int copy_count)
{
    (void)copied_sequence;
    (void)copy_count;
    FM_FocalHostXp4_trace(0x40, mode);
    post_held();
    if (output_calls != FM_last_output_calls) {
        FM_last_output_calls = output_calls;
        FM_FocalHost_stockFrame();
    }
    (void)mode;
    FM_FocalHost_outputBoundary();
    FM_FocalHostPacer_pass(&pacer);
}

void FM_FocalHostProvider_layoutScope(int open) { (void)open; }
int FM_FocalHostProvider_observe(void)
{
    xpp_gl_set_output_observer(output_pass);
    return 0;
}


/* No language byte is located on this generation yet: English once the stock font is ready,
 * which gates every glyph call the host makes. */
void FM_FocalHost_inputSound(void) {}
unsigned int FM_FocalHost_language(void)
{
    return FM_FocalHost_fontReady() ? 1u : 0u;
}

void FM_FocalHostProvider_maintain(void) { FM_FocalHostPacer_step(&pacer); }
