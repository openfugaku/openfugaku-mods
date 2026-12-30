#ifndef FM_FOCAL_HOST_H
#define FM_FOCAL_HOST_H

/* The Focal host: runs Focal on the camera's screen for whatever features
 * attached to it (README.md). There is one host per image. It frames them,
 * feeds them input, draws them, and hands the screen to stock and back. A
 * feature never owns the display, a task, a stack or a GL context.
 *
 * Beside this header: fm_focal_host_frame.h (frames, marks, drawing),
 * fm_focal_host_touch.h, fm_focal_host_display.h (which output, and holding
 * for a switch) and fm_focal_host_renderer.h (the GL renderer).
 *
 * Contexts. Keys: decided in stock's key path; no blocking, no drawing, only
 * the provider's own state. Step: the host's task; input, the provider's work
 * and layout. Draw: under the host's claim on the display. */
#include <stdint.h>

struct Focal_AccessibilityPreferences;
struct Focal_Artwork;
struct Focal_Event;
struct Focal_GestureParams;
struct Focal_UI;
struct FM_FocalFrames;
struct FM_FocalObserver;

/* A Focal component (Focal_LayerComponent): declares content from its props. */
typedef void (*FM_FocalComponent)(const void *props);

/* What the host refuses, fails with or records. The GL driver reports its own
 * codes; callers can tell the two apart. */
enum FM_FocalError {
    FM_FOCAL_ERROR_ASSET_POST = -100,
    FM_FOCAL_ERROR_GLYPH_RASTER = -101,
    FM_FOCAL_ERROR_STACK_GUARD = -102,
    /* Recorded, never latched: a frame waited past its limit for glyphs and
     * drew with them blank; they draw when they arrive. */
    FM_FOCAL_ERROR_GLYPH_LATE = -103,
    FM_FOCAL_ERROR_SPARE_MEMORY = -104,
    FM_FOCAL_ERROR_CLAY_INIT = -105,
    /* Recorded, never latched: an output switch held the frame step past
     * FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS and Focal drew again without stock's word. */
    FM_FOCAL_ERROR_OUTPUT_HOLD = -106,
    FM_FOCAL_ERROR_LAYOUT_COLLECT = -111,
    FM_FOCAL_ERROR_VECTOR_PREPARE = -113,
    FM_FOCAL_ERROR_LAYER_GL_BUILD = -114,
    FM_FOCAL_ERROR_LAYER_GL_DRAW = -115,
    FM_FOCAL_ERROR_LAYER_GL_CREATE = -116,
    /* Attach: a required part of the descriptor is missing. */
    FM_FOCAL_ERROR_INVALID_CONFIG = -117,
    FM_FOCAL_ERROR_STACK_ALLOC = -118,
    FM_FOCAL_ERROR_TEARDOWN_HOLD = -119,
    FM_FOCAL_ERROR_KEY_FILTER_REGISTER = -120,
    FM_FOCAL_ERROR_SETTINGS_OBSERVER_REGISTER = -121,
    FM_FOCAL_ERROR_FAILED = -122,
    FM_FOCAL_ERROR_STOPPING = -123,
    FM_FOCAL_ERROR_KEY_RESULT_REGISTER = -124,
    /* The UI queue refused the frame step's post. */
    FM_FOCAL_ERROR_STEP_POST = -125,
    /* A posted frame step had not started after FM_FOCAL_STEP_RUN_MS. */
    FM_FOCAL_ERROR_STEP_NOT_RUN = -126,
    /* A posted glyph job had not started after FM_FOCAL_GLYPH_JOB_RUN_MS. */
    FM_FOCAL_ERROR_GLYPH_JOB_NOT_RUN = -127,
    /* A run on one of the host's stacks wrote below its end. */
    FM_FOCAL_ERROR_STACK_OVERFLOW = -128,
    /* Attach: as many are attached as the host takes. */
    FM_FOCAL_ERROR_FULL = -129,
    /* Attach: a warm or resident page has the host to itself. */
    FM_FOCAL_ERROR_EXCLUSIVE = -130,
    /* Attach: this generation has no overlay host. */
    FM_FOCAL_ERROR_UNSUPPORTED = -131,
    /* Request-open: another page is open or opening. */
    FM_FOCAL_ERROR_PAGE_OPEN = -132,
    /* Request-open or attach: this page was never attached, or is already. */
    FM_FOCAL_ERROR_ATTACHED = -133,
};

/* What only some generations can do. */
enum FM_FocalCapability {
    FM_FOCAL_CAPABILITY_TOUCH,         /* a touch panel the host reads */
    FM_FOCAL_CAPABILITY_GPU_LAYER,     /* a GL layer of the host's own; else stock's overlay */
    FM_FOCAL_CAPABILITY_OUTPUTS,       /* LCD and viewfinder told apart, each with its size */
    FM_FOCAL_CAPABILITY_OVERLAYS,      /* overlays over the shooting display */
    FM_FOCAL_CAPABILITY_WAKE_AFTER,    /* a step after a delay with no event */
    FM_FOCAL_CAPABILITY_RECLAIM,       /* storage given back while nothing is shown */
};
int FM_FocalHost_supports(enum FM_FocalCapability capability);

/* ---- What attaches ------------------------------------------------------- */

/* A page step's own work done, what the host does next. A page is open while
 * its step answers anything but IDLE. */
enum FM_FocalStep {
    FM_FOCAL_IDLE,
    FM_FOCAL_LAYOUT,     /* lay the component out and draw it, touches first */
    /* Keep the last layout, also over pending invalidations, while the model
     * catches up. The provider arranges the later step. */
    FM_FOCAL_HOLD_FRAME,
};

/* What a provider runs. Callbacks run in the step unless noted. */
struct FM_FocalRoot {
    /* Required. Keys: a press the provider takes (1) is its own: its repeats
     * and release come back with `taken` set, also after its page closed, and
     * never reach stock. Repeats and releases of a press left to stock come
     * here without `taken` and go to stock unless this takes them. Deliver
     * keys to the toolkit with FM_FocalHost_dispatch. */
    int (*key)(unsigned int key, unsigned int phase, int taken);
    /* Keys: after every filter dispatch, with whether the event was consumed. */
    void (*key_result)(unsigned int key, unsigned int phase, int consumed);
    /* Required: the provider's own work. */
    enum FM_FocalStep (*step)(void);
    /* Required: the root component, props and opening key. The key changes
     * when the current declaration starts afresh; props and opening may be
     * null when unneeded. A null component while no page is open. Any
     * context. */
    void (*component)(FM_FocalComponent *component, const void **props,
                      unsigned int *opening);
    /* Release stock-side holdings; 1 once nothing is held. */
    int (*stop)(void);
    /* The host latched `error` and gives the display back to stock. */
    void (*failed)(int error);
    /* Any task: the display's GL context is going (stock's standby) or gone.
     * Drop what was kept in GL. Set flags only. */
    void (*context_lost)(void);
    /* Presentation policy. */
    int (*reduce_motion)(void);
    /* Preferences, read before layout. */
    struct Focal_AccessibilityPreferences (*accessibility)(void);
    /* After a step during which another was requested: 1 when the provider's
     * own timer asks for that step within a few milliseconds. The host then
     * does not put its task to sleep for a tick first, which can take two
     * (X-T20: 10 to 20 ms). Only for a motion during which no other task has
     * a frame to draw: it gets less of the processor. */
    int (*paced)(void);
};

/* What a warm page's content follows (struct FM_FocalWarm.changes). */
enum FM_FocalChange {
    FM_FOCAL_CHANGE_SETTINGS = 1u, /* a stock setting was applied: lay out */
    FM_FOCAL_CHANGE_LANGUAGE = 2u, /* stock's language and fonts: lay out every layer */
    FM_FOCAL_CHANGE_STOCK = 4u,    /* stock drew a frame: its cursor may have moved */
    FM_FOCAL_CHANGE_FRAME = 8u,    /* the host is taking a frame step */
    FM_FOCAL_CHANGE_APP = 16u,     /* first signal bit available to the provider */
};

/* A warm page: mounted at its entry key (FM_FocalHost_mountWarm) and laid out
 * while closed, so that its first frame shows at once. Its entry trigger is
 * the provider's key policy, which calls FM_FocalHost_presentWarm. */
struct FM_FocalWarm {
    /* Any context: stay mounted now (the menu: in shooting mode). */
    int (*keep)(void);
    /* Any context: the page is warm and closed, whatever stock shows. */
    int (*stays)(void);
    /* Any context: the starting state's identity; a new one mounts again. */
    unsigned int (*start_key)(void);
    /* Mount at the starting state. 0, 1 not yet, <0. */
    int (*mount)(void);
    /* The page is mounted (it may have been unmounted since). */
    int (*mounted)(void);
    /* Stock's display task, each frame stock shows: ask for a step that
     * retires a warm page whose stock context has ended. */
    void (*retire)(void);
    unsigned int changes; /* enum FM_FocalChange bits */
};

/* The display's output clock. */
struct FM_FocalClock {
    /* Record the output boundary that just completed. Null when `counts`
     * needs no boundary. */
    void (*boundary)(void);
    /* The timestamp of the output boundary that will show a frame prepared
     * `periods_ahead` intervals from now; zero until a boundary was read. */
    unsigned int (*counts)(unsigned int periods_ahead);
};

/* The presentation time on a body without a timestamped output boundary: the
 * millisecond clock and the display period in the 3 MHz ticks touch reports
 * are stamped in (`clock_per_ms` 3000), wrapping as they do. */
static inline unsigned int FM_FocalClock_fromMs(unsigned int now_ms, unsigned int periods_ahead,
                                                unsigned int period_ms)
{
    return (now_ms + (periods_ahead + 1u) * period_ms) * 3000u;
}

/* A page provider. Constant, and valid for the camera's running time. */
struct FM_FocalPage {
    const struct FM_FocalRoot *root;         /* required */
    const struct Focal_Artwork *artwork;     /* required (focal_assets.h) */
    /* The touch panel's parameters: required with FM_FOCAL_CAPABILITY_TOUCH. */
    const struct Focal_GestureParams *touch;
    const struct FM_FocalClock *clock;       /* null: the host's own */
    /* Stock key phases. Required. */
    int (*key_pressed)(unsigned int phase);
    int (*key_released)(unsigned int phase);
    /* Return zero for a one-shot code (a dial's detent, a wheel, a
     * notification), which has no release. Null: every code has one. */
    int (*key_has_release)(unsigned int key);
    /* What tools and debug checks follow (fm_focal_host_frame.h). Of a page
     * that shares the host, only `updated` of the closed ones is called. */
    const struct FM_FocalObserver *observer;
    /* The open page stays mounted but a stock screen covers it: the host keeps
     * the page's storage, gives the display to stock, and takes it back once
     * this answers 0. The provider still decides its keys. */
    int (*covered)(void);
    /* Keys, after a failure: nonzero clears it and the key is handled as
     * usual (an entry that opens the page again). Null: never. */
    int (*retry)(unsigned int key, unsigned int phase);
    /* The page can open by itself: nonzero while stock's frames may wake the
     * host for it. */
    int (*standby)(void);
    /* Between pieces of the page's work (parts of an atlas upload; on
     * X-Processor 4 also before each run of the glyph job), on the UI task. It
     * may sleep: a page prepared out of sight can leave the core to stock. */
    void (*between_work)(void);
    /* Install a log on a new toolkit. */
    void (*touch_log)(struct Focal_UI *ui);
    /* A warm page. It has the host to itself: no other page attaches. */
    const struct FM_FocalWarm *warm;
    /* Nonzero: the toolkit and the display stay open while the page is
     * closed. It has the host to itself. */
    int resident;
    /* Nonzero: the provider calls show, release and close itself, as a warm
     * or resident page always does. Otherwise the host shows an open page. */
    int shows_itself;
    /* The frames provider; null: the generation's own. */
    const struct FM_FocalFrames *frames;
    /* Zeroed memory the host takes everything from on a generation whose
     * storage is the feature's (X-Processor 5): 16-byte aligned, as much as
     * the pages need at their peak. Others ignore it. */
    void *storage;
    uint32_t storage_bytes;
};

/* An overlay over the shooting display. Transparent where its component draws
 * nothing: stock's display and live view stay visible, and a translucent
 * background dims them. Shown while `shown` answers nonzero, the camera is
 * shooting, and neither a page nor a stock menu is open. */
struct FM_FocalOverlay {
    /* Required. Any task; cheap, no side effects. */
    int (*shown)(void);
    /* Required: declare the content. Colors, including a night palette, are
     * the component's own choice. */
    void (*component)(void);
    /* Keys the overlay takes while it is shown; nonzero takes the press, whose
     * repeats and release then come here with `taken` set, also after it hides.
     * Overlays are asked from the top down, before any page. Null: none. */
    int (*key)(unsigned int key, unsigned int phase, int taken);
    const struct Focal_Artwork *artwork;     /* optional */
    /* Null: stock keeps the touches. */
    const struct Focal_GestureParams *touch;
    /* Place in the stack: higher ones draw over lower ones; equal ones in the
     * order they attached. */
    int order;
    /* Nonzero: may be shown on an output whose picture is recorded. */
    int recordable;
};

#define FM_FOCAL_PAGES 4u
#define FM_FOCAL_OVERLAYS 4u

/* At start-up, on the host's task, in any order. 0, or why it was refused:
 * incomplete (INVALID_CONFIG), one too many (FULL), attached twice (ATTACHED),
 * the host belongs to a warm or resident page (EXCLUSIVE), no overlay host
 * (UNSUPPORTED), or what the generation could not start. */
int FM_FocalHost_attachPage(const struct FM_FocalPage *page);
int FM_FocalHost_attachOverlay(const struct FM_FocalOverlay *overlay);

/* Ask for `page` to open: its next step opens it. 0, or PAGE_OPEN while
 * another page is open or was asked for first, ATTACHED for a page that never
 * attached, FAILED while a failure is latched, STOPPING. Any task. */
int FM_FocalHost_requestOpen(const struct FM_FocalPage *page);
/* Whether a page, or this one, was open at the last step. */
int FM_FocalHost_pageOpen(void);
int FM_FocalHost_pageIsOpen(const struct FM_FocalPage *page);
/* Whether the overlay is on the screen, as of the last step. */
int FM_FocalHost_overlayShown(const struct FM_FocalOverlay *overlay);

/* ---- Warm pages ---------------------------------------------------------- */

/* Mounted at the starting state with its latest revision drawn. */
int FM_FocalHost_warmCurrent(void);
/* Mounted at the starting state, drawn or not: mounting again would open the
 * page anew and lay all of it out. */
int FM_FocalHost_warmAtStart(void);
/* The mounted page stands for the starting state it reports now: a closed
 * page kept mounted is not mounted again. */
void FM_FocalHost_warmAdopt(void);
/* Keys. Mount now (0, 1 not yet, <0). */
int FM_FocalHost_mountWarm(void);
/* Keys. Take the display and, when current, show the last drawn frame before
 * any new layout (0, 1 while stock changes to another output, <0). */
int FM_FocalHost_presentWarm(void);

/* ---- Asking for frames ---------------------------------------------------
 * Any task may ask; requests coalesce into one step. Nothing runs while
 * nothing asks. */

/* Take a step. */
void FM_FocalHost_schedule(void);
/* The content changed: lay it out at the next step. */
void FM_FocalHost_changed(void);
/* The display was taken again or a new page opened: lay out and draw a frame
 * at the next step even if nothing changed. */
void FM_FocalHost_redraw(void);
/* A step about `ms` from now, for a deadline nothing else wakes. A later call
 * replaces the pending one. 0, or <0 where the generation steps on events
 * only (FM_FOCAL_CAPABILITY_WAKE_AFTER). */
__attribute__((warn_unused_result)) int FM_FocalHost_wakeAfter(unsigned int ms);
/* Queue matching component work (Focal_signal) for the next step. The caller
 * requests that step as usual. */
void FM_FocalHost_signal(uint32_t mask);
/* Run `work` once on the host's task; nonzero when its queue is full. */
int FM_FocalHost_post(void (*work)(void));
/* Run a bounded glyph or asset job off the host's task, where stock's font
 * engine may be called; nonzero when refused. */
int FM_FocalHost_postAssetJob(void (*job)(void));
/* What stock did, from whoever observes it: a setting was applied, a frame
 * was drawn. */
void FM_FocalHost_settingsApplied(void);
void FM_FocalHost_stockFrame(void);
/* Changes with every changed or redraw. */
unsigned int FM_FocalHost_contentRevision(void);
/* A new page opened: motion restarts with it. */
void FM_FocalHost_resetMotion(void);

/* ---- Input ---------------------------------------------------------------
 * The host records who took each held key. The taker gets its repeats and its
 * release, also after its page closed; every other event of the key goes to
 * stock. A release for a press stock never saw leaves no key held in stock. */

/* Keys: deliver `event` to the toolkit, the focused component first, then its
 * ancestors, then the page's own responder; whether it was taken. While the
 * step or a draw holds the tree, the event goes to a small overflow that the
 * next step delivers, and counts as taken. A full overflow adds a dial turn
 * to the newest queued turn of that dial and drops any other event, still
 * taken: an event the toolkit would get is never stock's. */
int FM_FocalHost_dispatch(struct Focal_Event *event);
/* From the root's own step, for an event it makes itself: delivered at once
 * and never queued. 1 taken, 0 not taken, -1 while queued input waits or a
 * draw holds the tree. */
int FM_FocalHost_dispatchOnStep(struct Focal_Event *event);
/* Events that found the tree held; stays zero. */
extern unsigned int FM_FocalHost_inputOverflowCount;
/* Presses a full held-key table left to stock with their releases, each also
 * logged as "FocalUI input declined"; stays zero. */
extern unsigned int FM_FocalHost_inputDeclinedCount;
/* Events a full overflow or the toolkit's full waiting table dropped, each
 * also logged as "FocalUI input dropped": keys faster than the UI. */
extern unsigned int FM_FocalHost_inputDroppedCount;
/* A key or touch was taken: step for the motion and placement it queued, and
 * lay out again unless it only moved a focus the toolkit draws. */
void FM_FocalHost_inputApplied(void);
/* A press the host's providers took is still down. */
int FM_FocalHost_keysHeld(void);
/* Give stock a whole press of its key `code`, its press then its release, as
 * if the user had pressed it. On the host's task. 0, or <0 when the
 * generation cannot or stock's queue refused. */
int FM_FocalHost_injectKey(unsigned int code);
/* Operation feedback for a key the toolkit took. */
void FM_FocalHost_inputSound(void);
/* X-Processor Pro: play a stock beep operation in place of the input sound of
 * the event being handled (SHUTTER SOUND's list). */
void FM_FocalHost_actionSound(unsigned int operation);

/* ---- The screen ---------------------------------------------------------- */

/* Take the display: 0, 1 not yet (ask again), <0. */
int FM_FocalHost_show(void);
/* Give the display and input to stock; the page stays. */
void FM_FocalHost_release(void);
/* Also end the GL session. */
void FM_FocalHost_close(void);
/* The display is released for closing: its view-only resources go. */
void FM_FocalHost_closing(void);
/* 1 from the moment release gives the display to stock until show takes it,
 * and while it is hidden or closed. */
int FM_FocalHost_givenToStock(void);

/* The frames provider's display lifecycle. A camera maps its GL session onto
 * it; a browser's page has the same states. */
enum FM_FocalDisplayState {
    FM_FOCAL_DISPLAY_CLOSED,
    FM_FOCAL_DISPLAY_OPENING,
    FM_FOCAL_DISPLAY_RUNNING,
    FM_FOCAL_DISPLAY_CLOSING,
    FM_FOCAL_DISPLAY_FAILED,
};
/* Before anything attached: closed, hidden, released. */
enum FM_FocalDisplayState FM_FocalHost_displayState(void);
int FM_FocalHost_displayHidden(void);
int FM_FocalHost_displayReleased(void);
/* Nothing of a closed or failed session is left: its display has ended and
 * its toolkit storage, which keeps a layout's error, is back. A failure
 * cleared before that fails again in the old storage. */
int FM_FocalHost_released(void);
/* Ask the frames provider for a frame, as its own draw path does. */
void FM_FocalHost_requestFrame(void);

/* The output's size in pixels; 1 when known. */
int FM_FocalHost_outputSize(unsigned int *width, unsigned int *height);
/* The size an output of this many pixels is laid out at: pages are laid out at
 * the LCD's width, and a finer output draws them larger. */
void FM_FocalHost_layoutSize(unsigned int *width, unsigned int *height);
/* The current output's pixels to one laid out pixel. */
float FM_FocalHost_screenScale(void);
/* Lay out for an output of this size from the next pass. 1 when it changed. */
int FM_FocalHost_setScreenSize(unsigned int width, unsigned int height);

/* Any task: the platform is about to end the display's GL context (stock's
 * standby), or its output is back. Meanwhile nothing draws or opens; then the
 * display closes, its storage goes and a new one opens. Nothing fails. */
void FM_FocalHost_contextLost(void);
void FM_FocalHost_contextRestored(void);
/* 0 from contextLost until the display that lost its context has closed. */
int FM_FocalHost_contextUsable(void);

/* ---- Errors and the end -------------------------------------------------- */

/* Latch the first fatal error, log it, tell the provider that was open (every
 * provider when none was) and give the display to stock. With no page open
 * and overlays shown, only the overlay that failed is dropped, until it is
 * next wanted. */
void FM_FocalHost_fail(int error);
int FM_FocalHost_failed(void);
/* Forget the latched failure: a later entry may open again. */
void FM_FocalHost_clearFailure(void);
/* Repeat on the host's task until it answers 0; afterwards nothing starts
 * again. */
int FM_FocalHost_stop(void);
/* The host is stopping or has stopped. */
int FM_FocalHost_tearingDown(void);

/* ---- The host's clock and storage ---------------------------------------- */

/* The clock key event times use, in milliseconds. */
unsigned int FM_FocalHost_timestampMs(void);
/* Step: let other tasks run for this many ticks. */
void FM_FocalHost_wait(unsigned int ticks);
/* Zero until stock's language setting, catalog and live font agree: glyphs
 * come from that font. Every ready language has a nonzero identity. */
unsigned int FM_FocalHost_language(void);
/* Stock's font can be called now, whatever the language reads. */
int FM_FocalHost_fontReady(void);
/* Storage of a feature of an open page. */
void *FM_FocalHost_allocate(unsigned int bytes);
void FM_FocalHost_free(void *block);

#endif
