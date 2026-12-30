/* The synthetic camera (include/fm_focal_host_fixture.h): every operation the
 * Focal host's shared source asks of a generation, over plain memory. */
#include "target/fm_focal_host_compile.h"
#include "../include/target/fm_focal_host_provider.h"
#include "fm_focal_host_fixture.h"
#include "focal_ui.h"
#include "focal_layer_layout.h"

#include <stdlib.h>

struct FM_FocalFixture FM_FocalFixture = {
    .shooting = 1,
    .capabilities = 1u << FM_FOCAL_CAPABILITY_OVERLAYS | 1u << FM_FOCAL_CAPABILITY_WAKE_AFTER |
                    1u << FM_FOCAL_CAPABILITY_RECLAIM | 1u << FM_FOCAL_CAPABILITY_OUTPUTS,
};
#define F FM_FocalFixture

/* ---- Work ------------------------------------------------------------------- */

#define QUEUE 32u
static void (*queue[QUEUE])(void);
static unsigned int queue_first, queue_count;
static int (*key_filter)(unsigned int, unsigned int, unsigned int);
static void (*step_timer)(void);
static void (*key_result)(unsigned int, unsigned int, unsigned int, int);
static int (*held_stop)(void *);
static void *held_context;

/* ---- The display ------------------------------------------------------------ */

static enum FM_FocalDisplayState state;
static int shown, wanted;
static unsigned int drawn_revision;

static void draw(void)
{
    const struct FM_FocalLayout *layout;
    if (!wanted || F.drawing_stuck || !(layout = FM_FocalHost_claimDraw())) return;
    wanted = 0;
    if (layout->app) {
        drawn_revision = layout->revision;
        ++F.frames;
        FM_FocalHost_frameDrawn(layout->pass->sequence);
    }
    FM_FocalHost_releaseDraw();
    FM_FocalHost_framePresented(F.now_ms);
    FM_FocalHost_presented();
}

unsigned int FM_FocalFixture_run(unsigned int limit)
{
    unsigned int ran = 0;
    while (queue_count && ran < limit) {
        void (*work)(void) = queue[queue_first];
        queue_first = (queue_first + 1u) % QUEUE;
        --queue_count;
        ++ran;
        ++F.steps;
        work();
        draw();
    }
    return ran;
}

void FM_FocalFixture_timer(void) { step_timer(); }

int FM_FocalFixture_key(unsigned int key, unsigned int phase)
{
    const int taken = key_filter && key_filter(key, 0, phase);
    if (key_result) key_result(key, 0, phase, taken);
    return taken;
}

int FM_FocalFixture_teardown(void) { return held_stop ? held_stop(held_context) : 0; }

/* ---- The frames part --------------------------------------------------------- */

int FM_FocalFrames_admit(const struct FM_FocalPage *page)
{
    return page->frames ? FM_FOCAL_ERROR_INVALID_CONFIG : 0;
}
struct FM_GLDisplay *FM_FocalFrames_glDisplay(void) { return 0; }
unsigned int FM_FocalFrames_bytes(enum FM_FocalBuffer buffer) { (void)buffer; return 0; }
enum FM_FocalDisplayState FM_FocalFrames_state(void) { return state; }
int FM_FocalFrames_hidden(void) { return !shown && !F.leaves_late; }
int FM_FocalFrames_released(void) { return state == FM_FOCAL_DISPLAY_CLOSED; }
int FM_FocalFrames_presentationTime(unsigned int periods_ahead, unsigned int *now)
{
    *now = F.now_ms + periods_ahead * 16u;
    return 1;
}
void FM_FocalFrames_present(void) { wanted = 1; }
void FM_FocalFrames_requestFrame(void) { wanted = 1; }
int FM_FocalFrames_error(void) { return FM_FOCAL_ERROR_FAILED; }

static Clay_Dimensions measure(Clay_StringSlice text, Clay_TextElementConfig *config, void *context)
{
    (void)config; (void)context;
    return (Clay_Dimensions){(float)text.length * 10.0f, 20.0f};
}

int FM_FocalFrames_storage(unsigned int *width, unsigned int *height,
                           struct Focal_LayerLayoutHooks *hooks)
{
    *width = 720;
    *height = 480;
    *hooks = (struct Focal_LayerLayoutHooks){.measure = measure};
    return 0;
}
int FM_FocalFrames_open(void)
{
    state = FM_FOCAL_DISPLAY_RUNNING;
    FM_FocalHost_schedule();
    return 0;
}
void FM_FocalFrames_invalidate(void) {}
unsigned int FM_FocalFrames_drawn(void) { return drawn_revision; }
void FM_FocalFrames_reset(void) {}
int FM_FocalFrames_assetsArrived(void) { return F.glyphs_arrived; }
int FM_FocalFrames_layoutBegin(void)
{
    const int arrived = F.glyphs_arrived;
    F.glyphs_arrived = 0;
    return arrived;
}
int FM_FocalFrames_layoutEnd(const struct FM_FocalLayout *layout) { (void)layout; ++F.layouts; return 0; }
int FM_FocalFrames_animating(void) { return 0; }
void FM_FocalFrames_setScreenSize(unsigned int width, unsigned int height) { (void)width; (void)height; }
void FM_FocalFrames_closing(void) {}
int FM_FocalFrames_releaseStorage(void) { drawn_revision = 0; return 0; }
int FM_FocalFrames_still(void) { return 0; }

/* ---- The provider -------------------------------------------------------------- */

uint32_t FM_FocalHostProvider_capabilities(void) { return F.capabilities; }
int FM_FocalHostProvider_admit(const struct FM_FocalPage *page) { (void)page; return 0; }

void *FM_FocalHostProvider_reserve(enum FM_FocalBuffer buffer, unsigned int bytes,
                                   unsigned int alignment)
{
    void *block;
    (void)buffer; (void)alignment;
    if (F.refuse_storage || !(block = calloc(1, bytes))) return 0;
    ++F.blocks;
    return block;
}
void FM_FocalHostProvider_release(void *storage)
{
    if (!storage) return;
    --F.blocks;
    free(storage);
}
void FM_FocalHostProvider_maintain(void) {}
void FM_FocalHostProvider_runOnStack(void *stack_top, void (*function)(void *), void *context)
{
    (void)stack_top;
    function(context);
}
void *FM_FocalHostProvider_allocate(unsigned int bytes)
{
    return FM_FocalHostProvider_reserve(FM_FOCAL_BUFFER_UI_ALLOCATOR, bytes, 8);
}
void FM_FocalHostProvider_free(void *block) { FM_FocalHostProvider_release(block); }

int FM_FocalHostProvider_hold(int (*stop)(void *), void *context)
{
    held_stop = stop;
    held_context = context;
    return 1;
}
int FM_FocalHostProvider_stopping(void) { return 0; }
void FM_FocalHostProvider_hidden(void) { ++F.releases; }
void FM_FocalHostProvider_text(const char *text, unsigned int value)
{
    (void)text;
    ++F.logs;
    F.last_error = (int)value;
}
void FM_FocalHostProvider_firstFrame(void) {}

int FM_FocalHostProvider_post(void (*callback)(void))
{
    if (F.refuse_posts || queue_count == QUEUE) return 1;
    if (F.preempts) { callback(); return 0; }
    queue[(queue_first + queue_count++) % QUEUE] = callback;
    return 0;
}
int FM_FocalHostProvider_postGlyphJob(void (*job)(void)) { return FM_FocalHostProvider_post(job); }
int FM_FocalHostProvider_wakeAfter(unsigned int ms, void (*wake)(void))
{
    (void)wake;
    if (!(F.capabilities & 1u << FM_FOCAL_CAPABILITY_WAKE_AFTER)) return -1;
    F.wake_ms = ms;
    F.wake_armed = 1;
    return 0;
}
int FM_FocalHostProvider_stepDeadline(unsigned int ms, void (*check)(void))
{
    if (!F.step_timer) return -1;
    F.timer_ms = ms;
    step_timer = check;
    return 0;
}
int FM_FocalHostProvider_layoutStops(void) { return F.full_press && !--F.full_press; }

enum FM_FocalDisplayOwner FM_FocalHostProvider_output(enum FM_FocalDisplayReason *reason,
                                                      uint32_t *facts)
{
    (void)reason;
    *facts = 0;
    return FM_FOCAL_DISPLAY_LCD;
}
int FM_FocalHostProvider_outputRecorded(void) { return F.recorded; }
int FM_FocalHostProvider_shooting(void) { return F.shooting; }
int FM_FocalHostProvider_show(struct FM_GLDisplay *display)
{
    (void)display;
    ++F.shows;
    shown = 1;
    return 0;
}
void FM_FocalHostProvider_hide(struct FM_GLDisplay *display) { (void)display; ++F.hides; shown = 0; }
void FM_FocalHostProvider_close(struct FM_GLDisplay *display)
{
    (void)display;
    ++F.closes;
    shown = wanted = 0;
    state = FM_FOCAL_DISPLAY_CLOSED;
}
int FM_FocalHostProvider_filter(int (*filter)(unsigned int, unsigned int, unsigned int))
{
    key_filter = filter;
    return 0;
}
int FM_FocalHostProvider_filterResult(void (*observer)(unsigned int, unsigned int, unsigned int, int))
{
    key_result = observer;
    return 0;
}
void FM_FocalHostProvider_keyReleased(unsigned int key) { F.stock_released = key; }
int FM_FocalHostProvider_injectKey(unsigned int code) { F.injected = code; return 0; }
int FM_FocalHostProvider_observe(void) { return 0; }
void FM_FocalHostProvider_layoutScope(int open) { (void)open; }

int FM_FocalHost_outputSize(unsigned int *width, unsigned int *height)
{
    *width = 720;
    *height = 480;
    return 1;
}
unsigned int FM_FocalHost_timestampMs(void) { return F.now_ms; }
void FM_FocalHost_wait(unsigned int ticks) { F.now_ms += ticks * 10u; }
unsigned int FM_FocalHost_language(void) { return 1; }
int FM_FocalHost_fontReady(void) { return 1; }
void FM_FocalHost_inputSound(void) {}
