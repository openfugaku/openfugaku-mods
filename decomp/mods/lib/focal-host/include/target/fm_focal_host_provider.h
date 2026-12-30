#ifndef FM_FOCAL_HOST_PROVIDER_H
#define FM_FOCAL_HOST_PROVIDER_H

/* Private to the Focal host: what its shared source (this library's own
 * files), its engine (camera/), its GL renderer (camera/gl/) and a
 * generation's provider supply each other.
 *
 * The shared source is the hub: a generation's provider calls only it, and
 * the engine calls the shared source and the provider. Placement and
 * capacities that a generation decides at compile time are in its
 * target/fm_focal_host_compile.h. */
#include "../fm_focal_host_frame.h"
#include "../fm_focal_host_display.h"

/* ---- The generation's provider ------------------------------------------- */

enum FM_FocalBuffer {
    FM_FOCAL_BUFFER_TOOLKIT,
    FM_FOCAL_BUFFER_LAYOUT,
    FM_FOCAL_BUFFER_HOST_STACKS,
    FM_FOCAL_BUFFER_RENDER_STORAGE,
    FM_FOCAL_BUFFER_GLYPH_CACHE,
    FM_FOCAL_BUFFER_UI_ALLOCATOR,
    /* The glyph atlas pixels of a build that keeps them outside the cache
     * state (X70_GLYPHS_EXTERNAL_PAGES): write-once data the GPU reads, with no
     * atomic words, so a body may place them in uncached graphics memory. */
    FM_FOCAL_BUFFER_GLYPH_PAGES
};

/* Bit 1u << enum FM_FocalCapability for each the generation has, except
 * touch, which the touch part answers. */
uint32_t FM_FocalHostProvider_capabilities(void);

/* Attach: what the page brings that this generation needs. 0 or <0. */
int FM_FocalHostProvider_admit(const struct FM_FocalPage *page);
/* Reserve one buffer; release may refuse and retry at a later maintain. */
void *FM_FocalHostProvider_reserve(enum FM_FocalBuffer buffer, unsigned int bytes,
                                   unsigned int alignment);
void FM_FocalHostProvider_release(void *storage);
/* The start of every step: retries releases the body refused (storage it can
 * only return in some modes). Never blocks. */
void FM_FocalHostProvider_maintain(void);
/* Run one callback with a bounded stack. */
void FM_FocalHostProvider_runOnStack(void *stack_top, void (*function)(void *), void *context);
/* The toolkit's small allocation path (operator state, lists, text). */
void *FM_FocalHostProvider_allocate(unsigned int bytes);
void FM_FocalHostProvider_free(void *block);

/* Register a resource the host's teardown owns. A positive handle is held;
 * zero means the platform has no teardown registry; <0 refuses. */
int FM_FocalHostProvider_hold(int (*stop)(void *), void *context);
/* Nonzero once the platform is stopping or stock owns the display for good:
 * no new display or task may start. */
int FM_FocalHostProvider_stopping(void);
/* The display was hidden; a platform with an event log records it here. */
void FM_FocalHostProvider_hidden(void);
/* Record a textual event on platforms that have a log. */
void FM_FocalHostProvider_text(const char *text, unsigned int value);
/* The first frame since power-on was presented. */
void FM_FocalHostProvider_firstFrame(void);

/* Post one callback to the host's task; nonzero when its queue is full. */
int FM_FocalHostProvider_post(void (*callback)(void));
/* Post the glyph job to the task that rasterizes glyphs; 0 when posted. */
int FM_FocalHostProvider_postGlyphJob(void (*job)(void));
/* Call `wake` once, about `ms` from now, on a stock task; 0 when armed. A new
 * call rearms it. */
int FM_FocalHostProvider_wakeAfter(unsigned int ms, void (*wake)(void));
/* The same, apart from wakeAfter's: the posted frame step's deadline, and
 * between steps the next one's start. <0 where unsupported. */
int FM_FocalHostProvider_stepDeadline(unsigned int ms, void (*check)(void));
/* 1 once for each full press of the shutter button that a layout has not yet
 * made way for: the host's task handles the press, after the step. 0 while
 * the display is hidden (a mount's first layout always completes), and where
 * the press does not wait for the host's task or that is not known. */
int FM_FocalHostProvider_layoutStops(void);

/* Where stock shows its display now, as the owner sees it: LCD or EVF when
 * Focal can draw there, else STOCK with its reason. `facts` packs the body's
 * output facts for the status block. */
enum FM_FocalDisplayOwner FM_FocalHostProvider_output(enum FM_FocalDisplayReason *reason,
                                                      uint32_t *facts);
/* Nonzero while the output's picture is recorded. */
int FM_FocalHostProvider_outputRecorded(void);
/* The camera is shooting and no stock menu is open. Any task. */
int FM_FocalHostProvider_shooting(void);
/* The display's lifecycle, with the body's task priorities. `display` is the
 * host's GL layer, null where the frames provider owns the display. */
int FM_FocalHostProvider_show(struct FM_GLDisplay *display);
void FM_FocalHostProvider_hide(struct FM_GLDisplay *display);
void FM_FocalHostProvider_close(struct FM_GLDisplay *display);

int FM_FocalHostProvider_filter(int (*filter)(unsigned int, unsigned int, unsigned int));
int FM_FocalHostProvider_filterResult(void (*observer)(unsigned int, unsigned int,
                                                       unsigned int, int));
/* A release the host took for a press stock never saw: clear stock's held-key
 * flag. */
void FM_FocalHostProvider_keyReleased(unsigned int key);
/* FM_FocalHost_injectKey. */
int FM_FocalHostProvider_injectKey(unsigned int code);
/* Report stock's setting applications (FM_FocalHost_settingsApplied) and
 * completed frames (FM_FocalHost_stockFrame). 0 or <0. */
int FM_FocalHostProvider_observe(void);
/* Open (1) and close (0) one layout pass, around the page's components. */
void FM_FocalHostProvider_layoutScope(int open);

/* ---- The touch part ------------------------------------------------------ */

/* The body has a panel this part reads. */
int FM_FocalHostProvider_touchPresent(void);
/* Register the wake a report on a still page calls. */
int FM_FocalHostProvider_touchWake(void (*wake)(void));

/* ---- The frames part ----------------------------------------------------- */

/* The frames of the open page: the GL renderer (camera/gl/), or the provider a
 * page brings (camera/page-frames/). struct FM_FocalFrames describes the calls
 * and when each may come. */
/* Attach: 0 when this part can draw the page with what it brings. */
int FM_FocalFrames_admit(const struct FM_FocalPage *page);
/* The GL layer FM_FocalHostProvider_show takes, or null. */
struct FM_GLDisplay *FM_FocalFrames_glDisplay(void);
/* RENDER_STORAGE and GLYPH_CACHE bytes; 0 for a part that asks for its own. */
unsigned int FM_FocalFrames_bytes(enum FM_FocalBuffer buffer);
/* Only from camera/page-frames/, for a provider with no GL layer: the display
 * the page's frames own. */
int FM_FocalFrames_show(void);
void FM_FocalFrames_hide(void);
void FM_FocalFrames_close(void);
enum FM_FocalDisplayState FM_FocalFrames_state(void);
int FM_FocalFrames_hidden(void);
int FM_FocalFrames_released(void);
/* 1 with the time a frame laid out now is shown at, 0 for a display with no
 * clock. */
int FM_FocalFrames_presentationTime(unsigned int periods_ahead, unsigned int *now);
void FM_FocalFrames_present(void);
void FM_FocalFrames_requestFrame(void);
int FM_FocalFrames_error(void);
int FM_FocalFrames_storage(unsigned int *width, unsigned int *height,
                           struct Focal_LayerLayoutHooks *hooks);
int FM_FocalFrames_open(void);
void FM_FocalFrames_invalidate(void);
unsigned int FM_FocalFrames_drawn(void);
void FM_FocalFrames_reset(void);
int FM_FocalFrames_assetsArrived(void);
int FM_FocalFrames_layoutBegin(void);
int FM_FocalFrames_layoutEnd(const struct FM_FocalLayout *layout);
int FM_FocalFrames_animating(void);
void FM_FocalFrames_setScreenSize(unsigned int width, unsigned int height);
void FM_FocalFrames_closing(void);
int FM_FocalFrames_releaseStorage(void);
int FM_FocalFrames_still(void);

/* What the GL renderer asks of a generation. */
/* Prepare the body's storage layout and fill the display's platform-owned
 * storage and allocator configuration. */
int FM_FocalHostProvider_prepareStorage(unsigned int width, unsigned int height);
void FM_FocalHostProvider_displayStorage(struct FM_GLContextConfig *config,
                                         struct FM_GLDisplayStorage *storage);
/* The render target's own extent, 0 x 0 for the output's: 1 when a frame is
 * scaled to fill it, 0 when the output is a part of it. */
int FM_FocalHostProvider_renderViewport(unsigned short *width, unsigned short *height);

/* ---- The engine (camera/engine.c) ----------------------------------------- */

struct FM_FocalToolkit;
/* The live toolkit, or null. Tools read it by name. */
extern struct FM_FocalToolkit *FM_FocalHost__toolkit;
/* Run `call` inside the toolkit's step, or plainly while there is none. */
void FM_FocalEngine_within(void (*call)(void *), void *context);
/* One frame step, on the host's stack. */
void FM_FocalEngine_step(void *unused);
/* A key reached the providers: what it changes is laid out after it. */
void FM_FocalEngine_keyArrives(void);
/* On demand: close the display and give the storage back when nothing is
 * open. */
void FM_FocalEngine_retireClosed(void);
/* Give the toolkit's and the renderer's storage back now; 1 while something
 * still uses it. */
int FM_FocalEngine_retire(void);
/* The toolkit and its storage are gone. */
int FM_FocalEngine_retired(void);
/* Create the toolkit a resident host keeps: 0, 1 not yet, <0. */
int FM_FocalEngine_create(void);
/* A failure: motion and touches stop. */
void FM_FocalEngine_halt(void);
/* The next layout draws even without a new revision. */
void FM_FocalEngine_forgetDrawn(void);
int FM_FocalEngine_frameDrawn(void);
void FM_FocalEngine_settingsApplied(void);
void FM_FocalEngine_stockFrame(void);
void FM_FocalEngine_outputBoundary(void);
void FM_FocalEngine_touchWake(void);
void FM_FocalEngine_customChanged(void);
int FM_FocalEngine_setScreenSize(unsigned int width, unsigned int height);
/* Empty artwork and touch parameters, for an overlay that names none. */
const struct Focal_Artwork *FM_FocalEngine_noArtwork(void);
const struct Focal_GestureParams *FM_FocalEngine_noTouch(void);
unsigned int FM_FocalEngine_toolkitBytes(void);
unsigned int FM_FocalEngine_layoutBytes(void);

/* ---- The shared source ---------------------------------------------------- */

/* What the host draws and reads input with now. */
struct FM_FocalHostScene {
    /* The open page, and in between the last one; null while overlays or
     * nothing is shown. */
    const struct FM_FocalPage *page;
    const struct Focal_Artwork *artwork;
    const struct Focal_GestureParams *touch;
    int attached; /* 0 before anything attached */
};
extern struct FM_FocalHostScene FM_FocalHost__scene;
extern const struct FM_FocalWarm *FM_FocalHost__warm;
/* The display clock's units (struct FM_FocalClock): the page's clock or, for a
 * page that brings none and for overlays, the host's. */
void FM_FocalHost__clockBoundary(void);
/* Count a change, from any task: of anything, and of what a screen reads. */
void FM_FocalHost__countChange(void);
void FM_FocalHost__countContent(void);
/* Whether a frame that moves waits for an output boundary, on the UI task:
 * `wait_ms` is 0 when one is due now, else how long until a motion that waits
 * for its time starts. */
int FM_FocalHost__motion(unsigned int *wait_ms);
/* Output boundaries the host has been given. */
extern volatile unsigned int FM_FocalHost__boundaries;
unsigned int FM_FocalHost__clockCounts(unsigned int periods_ahead, float counts_per_ms);
/* Call the page's observer's `member`, when it has one. */
#define FM_FOCAL_OBSERVE(member, ...) do { \
    const struct FM_FocalPage *page__ = FM_FocalHost__scene.page; \
    if (page__ && page__->observer && page__->observer->member) \
        page__->observer->member(__VA_ARGS__); \
} while (0)

/* Pages and overlays (host.c). */
int FM_FocalHost__start(void);
int FM_FocalHost__exclusive(void);
int FM_FocalHost__onDemand(void);   /* no toolkit or display while nothing is open */
int FM_FocalHost__standby(void);    /* on demand: stock's frames may wake the host */
enum FM_FocalStep FM_FocalHost__step(void);
void FM_FocalHost__component(FM_FocalComponent *component, const void **props,
                             unsigned int *opening);
void FM_FocalHost__updated(void);
int FM_FocalHost__oneShot(unsigned int key);
int FM_FocalHost__key(unsigned int key, unsigned int phase, int taken);
void FM_FocalHost__keyResult(unsigned int key, unsigned int phase, int consumed);
int FM_FocalHost__stopPages(void);
void FM_FocalHost__pagesFailed(int error);
void FM_FocalHost__contextLostNotice(void);
void FM_FocalHost__usePage(const struct FM_FocalPage *page);
/* A key's phase, as the page or, for overlays, every body's filters read it. */
int FM_FocalHost__pressed(unsigned int phase);
int FM_FocalHost__released(unsigned int phase);

/* Overlays (overlays.c). */
/* Draw and read touch with what the topmost shown overlay names. */
void FM_FocalHost__useOverlays(void);
int FM_FocalHost__overlaysFollow(int page_open);
int FM_FocalHost__overlaysWanted(void);
unsigned int FM_FocalHost__overlaysShown(void);
unsigned int FM_FocalHost__overlaysOpening(void);
void FM_FocalHost__overlaysHidden(void);
int FM_FocalHost__overlayKey(unsigned int key, unsigned int phase);
void FM_FocalHost__overlayTaken(unsigned int index, unsigned int key, unsigned int phase);
/* The engine's root component over the shown overlays, and what it declares
 * for the one at `index` from the bottom; the first that left the toolkit
 * with an error is reported. */
void FM_FocalHost__overlayRoot(const void *props);
void FM_FocalHost__overlayDeclare(unsigned int index);
void FM_FocalHost__overlayFaulted(unsigned int index);
/* A failure with no page open: drop the overlay that failed. 1 when one was. */
int FM_FocalHost__overlayDrop(void);

/* Who took each held key (input.c). */
enum { FM_FOCAL_OWNER_NONE, FM_FOCAL_OWNER_PAGE, FM_FOCAL_OWNER_OVERLAY = FM_FOCAL_OWNER_PAGE + FM_FOCAL_PAGES };
void FM_FocalHost__ownKey(unsigned int key, unsigned int owner);
unsigned int FM_FocalHost__keyOwner(unsigned int key);
int FM_FocalHost__filter(unsigned int key, unsigned int argument, unsigned int phase);
void FM_FocalHost__filterResult(unsigned int key, unsigned int operation, unsigned int phase,
                                int consumed);

/* Key events the engine could not deliver at once (camera/engine.c): the next
 * step reads up to the write cursor. */
extern volatile unsigned int FM_FocalHost__overflowRead, FM_FocalHost__overflowWrite;
/* While animationWaits, a motion waits for the time animationWakeMs. */
extern volatile unsigned int FM_FocalHost__animationWaits, FM_FocalHost__animationWakeMs;

/* Requests and stacks (requests.c). */
extern volatile unsigned int FM_FocalHost__contentRevision, FM_FocalHost__pending;
void *FM_FocalHost__reserve(enum FM_FocalBuffer buffer, unsigned int bytes, unsigned int alignment);
unsigned int FM_FocalHost__bufferBytes(enum FM_FocalBuffer buffer);
int FM_FocalHost__stacksCreate(void);
void FM_FocalHost__runOnHostStack(void (*function)(void *));
int FM_FocalHost__onHostStack(void);
void FM_FocalHost__runOnInputStack(void (*function)(void *), void *context);
/* Latch a step's first error; the next step fails the host with it. */
void FM_FocalHost__latchStepError(int error, const char *text, unsigned int waited_ms);
int FM_FocalHost__stepError(void);
void FM_FocalHost__stepErrorClear(void);

/* The screen, errors and the end (screen.c, failure.c). */
/* For a generation's provider: a toolkit is live; the newest layout's frame
 * is drawn. */
int FM_FocalHost__toolkitLive(void);
/* The host's task: a released display's layer is still on the panel. The
 * query that finds it hidden presents stock's frame. */
int FM_FocalHost__leavingPanel(void);
int FM_FocalHost__frameDrawn(void);
int FM_FocalHost__contextStep(void);
void FM_FocalHost__contextStockFrame(void);
int FM_FocalHost__teardownStep(void);
/* The storage of a failed session went back. */
void FM_FocalHost__failureRetired(void);
int FM_FocalHost__stop(void *unused);

/* The display owner (display_owner.c), on the host's task. */
void FM_FocalDisplay__follow(void);
int FM_FocalDisplay__changed(void);
void FM_FocalDisplay__drawn(unsigned int sequence);
void FM_FocalDisplay__failed(int error);
/* UILIB: stock drew a frame, which ends a hold to the next frame. */
void FM_FocalDisplay__stockFrame(void);

/* ---- Fault injection ------------------------------------------------------ */

/* A probe's refusals; every member optional. Null outside probes. */
struct FM_FocalHostFaults {
    /* 1: the frame step's post, 2: the key overflow with `pending` events. */
    int (*queue)(unsigned int queue, unsigned int pending);
    int (*allocation)(enum FM_FocalBuffer buffer, unsigned int bytes);
};
extern const struct FM_FocalHostFaults *FM_FocalHost__faults;

#endif
