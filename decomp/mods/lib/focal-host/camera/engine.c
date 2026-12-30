/* The host's engine: the toolkit and the layer tree, and one frame step over
 * them. The step runs the open page's work, then touches, layout and the draw request; keys go to the toolkit; drawing reads
 * the tree under a claim that the step and keys take too. What is open, who
 * owns a key, when a step is asked for, and failures are the shared source's
 * (../host.c, ../input.c, ../requests.c, ../failure.c). Every generation and
 * the browser compile this one file. */
#include "target/fm_focal_host_compile.h"
#include "../include/target/fm_focal_host_provider.h"
#include "../include/fm_focal_host_limits.h"
#include "../include/fm_focal_host_touch.h"
#include "focal_assets.h"
#include "focal_gesture.h"
#include "focal_layer_gl.h"
#include "focal_ui.h"
#include "fm_elapsed.h"
#include <stddef.h>
#include <string.h>

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

/* A warm page has the host to itself, so there is one or none. */
#define WARM FM_FocalHost__warm
#define LAYOUT_WIDTH 720u
/* The warm page's starting state as last mounted, and stock's language as
 * last laid out. */
static FM_FOCAL_SHARED unsigned int warm_key, language;
static FM_FOCAL_SHARED volatile unsigned int custom_changed;
/* Consecutive skipped layout frames; a good layout resets the count. */
#define FM_FOCAL_LAYOUT_SKIP_LIMIT 8u
static FM_FOCAL_SHARED volatile unsigned int layout_skipped;
/* A skipped frame may leave a partly built tree: draws wait for a good layout. */
static FM_FOCAL_SHARED volatile unsigned int layout_draw_blocked;
/* The frame after a skipped one asks for a draw once its layout succeeds. */
static FM_FOCAL_SHARED volatile unsigned int layout_frame_wanted;
/* The failed layout belongs to an opening that has not been shown yet: there
 * is no picture to keep, so it fails at once and the caller's fallback runs. */
static FM_FOCAL_SHARED volatile unsigned int layout_failed_unshown;
static FM_FOCAL_SHARED volatile unsigned int retiring_storage;

static unsigned int requested_revision;
/* The next step advances motion. While FM_FocalHost__animationWaits, the refresh at or
 * after FM_FocalHost__animationWakeMs steps one for a motion that waited. */
FM_FOCAL_SHARED volatile unsigned int FM_FocalHost_animationTick;
/* Stepping stopped: once its last frame is shown, one more frame is owed.
 * It draws nothing, and the display takes an empty frame as its cue to bring
 * its second scanout buffer up to date (gl-display's idle transfer). Without
 * it the next key's first frame copies everything the motion changed and
 * can miss its boundary. */
static FM_FOCAL_SHARED volatile unsigned int settle_owed;
static FM_FOCAL_SHARED volatile unsigned int touch_frame_pending;
/* The key overflow's cursors (below). */
FM_FOCAL_SHARED volatile unsigned int FM_FocalHost__overflowRead, FM_FocalHost__overflowWrite;

/* ---- Toolkit and layer tree --------------------------------------------- */

#define TOOLKIT_LAYERS FM_FOCAL_LAYERS

/* Layout, touches and keys write the layer tree, and drawing reads it and
 * steps its flights, each under the tree claim. */
struct FM_FocalToolkit {
    struct Focal_Layer layers[TOOLKIT_LAYERS];
    struct Focal_DLSpan *compact_spans[TOOLKIT_LAYERS];
    struct Focal_LayerMemo roots[TOOLKIT_LAYERS];
    struct Focal_Owner owners[TOOLKIT_LAYERS];
    struct Focal_DLItem items[FM_FOCAL_ITEMS];
    char text[FM_FOCAL_TEXT_BYTES];
    struct Focal_DLArena arena;
    struct Focal_LayerTree tree;
    struct Focal_UI *ui;
    void *clay_memory;
    void *storage_allocation, *clay_allocation;
    /* What the last layout produced, and what the last commit published for
     * drawing (FM_FocalHost_claimDraw). */
    struct FM_FocalLayout laid_out, committed;
    /* A step waits for a draw to release the tree; layout every layer at
     * the next step (glyph metrics changed). */
    volatile unsigned int refresh_waiting, relayout_requested;
    /* The toolkit has motion or placement queued. */
    unsigned int pending;
    int error;
    FM_FocalComponent mounted;
    uint64_t ui_storage[];
};

/* Tools read the layer tree at FM_FocalHost__toolkit + FM_FocalHost_treeOffset,
 * and refuse a tree whose layers are not FM_FocalHost_layerBytes long. */
FM_FOCAL_SHARED struct FM_FocalToolkit *FM_FocalHost__toolkit;
const volatile unsigned int FM_FocalHost_treeOffset = offsetof(struct FM_FocalToolkit, tree);
/* Tools read the UI pointer from the tree's place
 * (tools/focalized_ui/observation.py). */
_Static_assert(offsetof(struct FM_FocalToolkit, ui) ==
                   offsetof(struct FM_FocalToolkit, tree) + sizeof(struct Focal_LayerTree),
               "the UI pointer follows the layer tree");
const volatile unsigned int FM_FocalHost_layerBytes = sizeof(struct Focal_Layer);
/* 0 free, 1 the frame step or a key, 2 a draw. */
static FM_FOCAL_SHARED volatile unsigned int tree_claim;
/* A draw found the tree claimed: the release asks for its frame again. */
static FM_FOCAL_SHARED volatile unsigned int draw_waiting;
/* What the last draw's animation step reported: a record moves (output
 * boundaries ask for draws), one waits for `animations_wake_ms` to start, or
 * one ended, left its watch or is followed (a UI step commits and runs its
 * owner). */
static FM_FOCAL_SHARED volatile unsigned int animations_moving, animations_waiting,
    animations_notified;
static FM_FOCAL_SHARED volatile uint32_t animations_wake_ms;

/* ---- Frame pipeline ------------------------------------------------------ */

/* One frame: the UI step's input, work, layout, placement and commit
 * (step_on_stack, render_step, lay_out), then the draw's animate, damage and
 * build (FM_FocalHost_claimDraw, the renderer). */
FM_FOCAL_SHARED struct FM_FocalStageTrace FM_FocalHostStages;
static unsigned int step_stages;
static FM_FOCAL_SHARED unsigned int draw_stages;

static void enter_stage(enum FM_FocalStage stage)
{
    struct FM_FocalStageTrace *trace = &FM_FocalHostStages;
    ++trace->entered[stage];
    if (stage < FM_FOCAL_FIRST_DRAW_STAGE) {
        if (step_stages & 1u << stage) return;
        step_stages |= 1u << stage;
        trace->step[trace->step_count++] = (uint8_t)stage;
    } else {
        if (draw_stages & 1u << stage) return;
        draw_stages |= 1u << stage;
        trace->draw[trace->draw_count++] = (uint8_t)stage;
    }
}

void FM_FocalHost_drawStage(enum FM_FocalStage stage)
{
    if (stage > FM_FOCAL_STAGE_ANIMATE && stage < FM_FOCAL_STAGES) enter_stage(stage);
}

static int claim_tree(void) { return __sync_bool_compare_and_swap(&tree_claim, 0, 1); }

/* Run `call` inside the toolkit's step, or plainly while there is none. */
void FM_FocalEngine_within(void (*call)(void *), void *context)
{
    if (FM_FocalHost__toolkit) Focal_step(FM_FocalHost__toolkit->ui, call, context);
    else call(context);
}

int FM_FocalEngine_retired(void) { return !FM_FocalHost__toolkit && !retiring_storage; }

const struct Focal_Artwork *FM_FocalEngine_noArtwork(void)
{
    static const struct Focal_Artwork none;
    return &none;
}

const struct Focal_GestureParams *FM_FocalEngine_noTouch(void)
{
    static const struct Focal_GestureParams none;
    return &none;
}

/* The shown overlays, from the bottom up. One alone is laid out on the screen
 * itself; several each get a screen of their own over the one below. */
void FM_FocalHost__overlayRoot(const void *props)
{
    struct Focal_UI *ui = FM_FocalHost__toolkit->ui;
    const unsigned int count = FM_FocalHost__overlaysShown();
    unsigned int index;
    (void)props;
    FOCAL_COMPONENT(Focal_OverlayRoot) {
        for (index = 0; index < count; ++index) {
            if (count == 1u) FM_FocalHost__overlayDeclare(index);
            else {
                CLAY(CLAY_IDI("focal-overlay", index), {
                    .layout = {.sizing = {CLAY_SIZING_PERCENT(1.0f), CLAY_SIZING_PERCENT(1.0f)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = (int16_t)index},
                }) {
                    FM_FocalHost__overlayDeclare(index);
                }
            }
            if (Focal_error(ui)) FM_FocalHost__overlayFaulted(index);
        }
    }
}

struct root_declaration {
    FM_FocalComponent *component;
    const void **props;
    unsigned int *revision;
};

static void declare_root(void *context)
{
    const struct root_declaration *declaration = context;
    FM_FocalHost__component(declaration->component, declaration->props,
                    declaration->revision);
}

static void declare_root_scoped(FM_FocalComponent *component,
                                const void **props, unsigned int *revision)
{
    const struct root_declaration declaration = {component, props, revision};
    Focal_step(FM_FocalHost__toolkit->ui, declare_root, (void *)&declaration);
}
struct host_step_call { enum FM_FocalStep result; };
static int mount(unsigned int key);
static void root_step_call(void *context)
{
    struct host_step_call *call = context;
    call->result = FM_FocalHost__step();
}

struct host_warm_mount_call { int result; };
static void warm_mount_call(void *context)
{
    struct host_warm_mount_call *call = context;
    call->result = WARM->mount();
}

static int warm_mount_scoped(void)
{
    struct host_warm_mount_call call = {0};
    Focal_step(FM_FocalHost__toolkit->ui, warm_mount_call, &call);
    return call.result;
}

struct warm_start_mount_call { int result; };
static void warm_start_mount_call(void *context)
{
    struct warm_start_mount_call *call = context;
    call->result = mount(WARM->start_key());
}

static int warm_start_mount_scoped(void)
{
    struct warm_start_mount_call call = {0};
    Focal_step(FM_FocalHost__toolkit->ui, warm_start_mount_call, &call);
    return call.result;
}

static int retire_runtime_storage(int yield_when_busy);
/* A key or a setting while the warm page is hidden, as each press in one of
 * stock's pickers brings. Laying the whole menu out again runs on stock's UI
 * task (X-E2S: about 580 ms a press, plus a hidden draw that holds VGLIB,
 * kit 126), so the hidden copy follows once stock has been still this long.
 * MENU sooner lays out what it shows. Written on stock's key and settings
 * tasks, read on the UI task. */
#define WARM_QUIET_MS 1000u
/* What asked for the next layout, for FM_FocalHost_layoutCause: */
enum { LAYOUT_SOURCE_KEY = 1u, LAYOUT_SOURCE_SETTINGS = 2u, LAYOUT_SOURCE_STOCK = 4u };
static volatile unsigned int layout_sources;
volatile unsigned int FM_FocalHost_layoutCause;
static volatile unsigned int warm_changed_ms, warm_change_waits;

static void warm_changed(void)
{
    WRITE(warm_changed_ms, FM_FocalHost_timestampMs());
    WRITE(warm_change_waits, 1);
}

/* Only a mounted warm page waits: the first mount runs at once. Bodies
 * without a wake timer lay out at once, as before. */
static int warm_waits_for_quiet(void)
{
    if (!READ(warm_change_waits)) return 0;
    const unsigned int still = FM_Elapsed_since(FM_FocalHost_timestampMs(), READ(warm_changed_ms));
    if (WARM && FM_FocalHost__toolkit && WARM->mounted() && WARM->stays() && FM_FocalFrames_hidden() &&
        still < WARM_QUIET_MS &&
        !FM_FocalHostProvider_wakeAfter(WARM_QUIET_MS - still, FM_FocalHost_schedule)) return 1;
    WRITE(warm_change_waits, 0);
    return 0;
}

void FM_FocalEngine_keyArrives(void)
{
    if (WARM) warm_changed();
    __sync_fetch_and_or(&layout_sources, LAYOUT_SOURCE_KEY);
}

void FM_FocalEngine_retireClosed(void)
{
    FM_FocalComponent component = 0;
    if (!FM_FocalHost__toolkit && FM_FocalFrames_released()) return;
    FM_FocalHost__component(&component, 0, 0);
    if (component) return;
    FM_FocalHost_close();
    retiring_storage = retire_runtime_storage(0);
    if (retiring_storage) FM_FocalHost_schedule();
}

int FM_FocalEngine_retire(void)
{
    if (retire_runtime_storage(0)) return 1;
    retiring_storage = 0;
    return 0;
}

/* A step that found a claim held waits for its release. */
static void wake_waiting_step(void)
{
    if (FM_FocalHost__toolkit && __sync_lock_test_and_set(&FM_FocalHost__toolkit->refresh_waiting, 0))
        FM_FocalHost_schedule();
}

static void release_tree(void)
{
    __sync_lock_release(&tree_claim);
    wake_waiting_step();
    /* So does a draw. */
    if (__sync_lock_test_and_set(&draw_waiting, 0)) FM_FocalFrames_requestFrame();
}

/* A flight waits to start at a time that has come. */
static int animation_wake_due(void)
{
    return READ(animations_waiting) &&
        FM_Elapsed_reached(FM_FocalHost_timestampMs(), READ(animations_wake_ms));
}

/* A draw's start under the tree claim: the app's state, and its flights
 * stepped to the boundary it presents at. */
static const struct FM_FocalLayout *begin_draw(struct FM_FocalToolkit *t)
{
    FM_FocalComponent component;
    const void *props;
    unsigned int current;
    /* An app that closed since its layout draws nothing more. */
    declare_root_scoped(&component, &props, &current);
    t->committed.app = component != 0;
    draw_stages = 0;
    FM_FocalHostStages.draw_count = 0;
    ++FM_FocalHostStages.draws;
    /* Animations run on to the boundary this draw presents at. */
    if (READ(animations_moving) || READ(animations_waiting)) {
        enter_stage(FM_FOCAL_STAGE_ANIMATE);
        unsigned int now;
        if (!FM_FocalFrames_presentationTime(0, &now)) now = FM_FocalHost_timestampMs();
        const struct Focal_AnimationStep step =
            Focal_animationStep(t->ui, (double)now, Focal_animationApplyLayer, &t->tree);
        WRITE(animations_moving, step.moving);
        WRITE(animations_wake_ms, (uint32_t)step.wake_ms);
        WRITE(animations_waiting, step.waiting);
        if (step.notify) {
            WRITE(animations_notified, 1);
            FM_FocalHost_schedule();
        }
    }
    return &t->committed;
}

const struct FM_FocalLayout *FM_FocalHost_claimDraw(void)
{
    if (!FM_FocalHost__toolkit || READ(layout_draw_blocked)) return 0;
    /* Marked before the claim, so a holder that releases it meanwhile sees
     * the mark. */
    WRITE(draw_waiting, 1);
    if (!__sync_bool_compare_and_swap(&tree_claim, 0, 2)) return 0;
    WRITE(draw_waiting, 0);
    return begin_draw(FM_FocalHost__toolkit);
}

const struct FM_FocalLayout *FM_FocalHost_drawFromLayoutEnd(void)
{
    return begin_draw(FM_FocalHost__toolkit);
}

void FM_FocalHost_releaseDraw(void) { release_tree(); }

int FM_FocalHost_animating(void)
{
    return READ(animations_moving) || READ(animations_waiting) || READ(animations_notified);
}

void FM_FocalHost_frameDrawn(unsigned int sequence)
{
    FM_FocalDisplay__drawn(sequence);
    Focal_frameDrawn(FM_FocalHost__toolkit->ui, sequence);
}
static int first_frame_logged;
void FM_FocalHost_framePresented(unsigned int now_ms)
{
    struct Focal_UI *ui = FM_FocalHost__toolkit->ui;
    if (!first_frame_logged) {
        first_frame_logged = 1;
        FM_FocalHostProvider_text("FocalUI first frame", now_ms);
        FM_FocalHostProvider_firstFrame();
    }
    FM_FocalHostStatus.presented = FM_FocalFrames_drawn();
    Focal_framePresented(ui, now_ms);
    /* A motion waiting for this presentation steps the next frame, through
     * the tick an animating refresh sets; nothing stepped while it waited. */
    if (Focal_presentationAwaited(ui)) {
        __sync_lock_test_and_set(&FM_FocalHost_animationTick, 1);
        FM_FocalHost_schedule();
    }
}

unsigned int FM_FocalEngine_toolkitBytes(void)
{
    return sizeof(struct FM_FocalToolkit) + Focal_storageSize();
}

unsigned int FM_FocalEngine_layoutBytes(void)
{
    return Focal_LayerLayout_memorySize(FM_FOCAL_ELEMENTS);
}

void FM_FocalHost_layoutSize(unsigned int *width, unsigned int *height)
{
    if (*width <= LAYOUT_WIDTH) return;
    *height = *height * LAYOUT_WIDTH / *width;
    *width = LAYOUT_WIDTH;
}

static FM_FOCAL_SHARED float screen_scale; /* 0 before the first screen: 1 */

float FM_FocalHost_screenScale(void)
{
    return screen_scale > 0.0f ? screen_scale : 1.0f;
}

/* The root layer is the laid out screen; the renderer draws it at the
 * output's own pixels through its viewport. */
static void set_screen(struct Focal_LayerTree *tree, unsigned int width, unsigned int height)
{
    const unsigned int output = width;
    FM_FocalHost_layoutSize(&width, &height);
    screen_scale = (float)output / (float)width;
    Focal_Layer_setFrame(tree, 0, 0.0f, 0.0f, (float)width, (float)height);
}

/* The toolkit over a tree whose root layer is the screen; the renderer's
 * storage first, since layout measures with its glyph atlas. 0, 1 not yet,
 * <0. */
int FM_FocalEngine_create(void)
{
    struct FM_FocalToolkit *t;
    struct Focal_LayerLayoutHooks hooks = {0};
    unsigned int width = 0, height = 0, clay_bytes;
    unsigned int toolkit_bytes = FM_FocalEngine_toolkitBytes();
    int result;
    if (FM_FocalHost__toolkit) return 0;
    /* Tools read the tree with these; the check keeps them linked. */
    if (FM_FocalHost_treeOffset != offsetof(struct FM_FocalToolkit, tree) ||
        FM_FocalHost_layerBytes != sizeof(struct Focal_Layer))
        return FM_FOCAL_ERROR_CLAY_INIT;
    if ((result = FM_FocalFrames_storage(&width, &height, &hooks))) return result;
    clay_bytes = Focal_LayerLayout_memorySize(FM_FOCAL_ELEMENTS);
    if (!clay_bytes) return FM_FOCAL_ERROR_SPARE_MEMORY;
    t = FM_FocalHost__reserve(FM_FOCAL_BUFFER_TOOLKIT, toolkit_bytes, 8);
    if (!t) return FM_FOCAL_ERROR_SPARE_MEMORY;
    memset(t, 0, toolkit_bytes);
    t->clay_memory = FM_FocalHost__reserve(FM_FOCAL_BUFFER_LAYOUT, clay_bytes, 8);
    if (!t->clay_memory) {
        FM_FocalHostProvider_release(t);
        return FM_FOCAL_ERROR_SPARE_MEMORY;
    }
    Focal_DLArena_init(&t->arena, t->items, FM_FOCAL_ITEMS, t->text, FM_FOCAL_TEXT_BYTES);
    Focal_LayerTree_init(&t->tree, t->layers, TOOLKIT_LAYERS, &t->arena, t->compact_spans);
    Focal_Layer_add(&t->tree, FOCAL_LAYER_NONE, 1u, FOCAL_LAYER_OPAQUE);
    set_screen(&t->tree, width, height);
    t->ui = Focal_create(t->ui_storage, Focal_storageSize());
    if (!t->ui || Focal_init(t->ui, &t->tree, t->owners, t->clay_memory, FM_FOCAL_ELEMENTS,
                              t->roots, &hooks)) {
        FM_FocalHostProvider_release(t->clay_memory);
        FM_FocalHostProvider_release(t);
        return FM_FOCAL_ERROR_CLAY_INIT;
    }
    Focal_setAllocator(t->ui, FM_FocalHost_allocate, FM_FocalHostProvider_free);
    if (FM_FocalHost__scene.page && FM_FocalHost__scene.page->touch_log) FM_FocalHost__scene.page->touch_log(t->ui);
    t->laid_out.ui = t->ui;
    t->laid_out.tree = &t->tree;
    t->committed = t->laid_out;
    t->committed.pass = Focal_captureFrame(t->ui);
    FM_FocalHost__toolkit = t;
    Focal_LayerGL_setCustomChanged(FM_FocalEngine_customChanged);
    Focal_LayerGL_setCustomMemory(FM_FocalHost_allocate, FM_FocalHost_free);
    return 0;
}
/* Holes from replaced lists are reclaimed before they can fill the arena. */
/* The last layout failure, for native probes and service reads: the UI's
 * error name (a string in the image), the layout error and the counts. */
volatile const char *FM_FocalHost_layoutFailureName;
volatile int FM_FocalHost_layoutFailureLayout;
volatile unsigned int FM_FocalHost_layoutFailures;

static void note_layout_failure(const struct Focal_UI *ui)
{
    FM_FocalHost_layoutFailureName = Focal_errorName(ui);
    FM_FocalHost_layoutFailureLayout = Focal_layoutError(ui);
    ++FM_FocalHost_layoutFailures;
}

static void compact_when_needed(struct FM_FocalToolkit *t)
{
    if (t->arena.items_used > t->arena.item_capacity / 4u * 3u ||
        t->arena.text_used > t->arena.text_capacity / 4u * 3u)
        Focal_LayerTree_compact(&t->tree);
}

/* One toolkit frame: layout, motion and placement. 0 when the root
 * declares nothing (the app closed during this step's work). */
static int run_frame(struct FM_FocalToolkit *t, unsigned int now)
{
    FM_FocalComponent component;
    const void *props;
    unsigned int opening, laid_out = FM_FocalHost__contentRevision;
    int transition;
    declare_root_scoped(&component, &props, &opening);
    if (!component) return 0;
    /* Null while overlays are shown: they have no policy of their own. */
    const struct FM_FocalRoot *const root = FM_FocalHost__scene.page ? FM_FocalHost__scene.page->root : 0;
    int reduced_motion = root && root->reduce_motion && root->reduce_motion();
    /* Components read reduced motion through Focal_accessibility(), so it
     * carries the page's motion policy even when the host has no other
     * preferences. */
    struct Focal_AccessibilityPreferences preferences = {0};
    if (root && root->accessibility) preferences = root->accessibility();
    reduced_motion |= (preferences.flags & FOCAL_REDUCED_MOTION) != 0;
    if (reduced_motion) preferences.flags |= FOCAL_REDUCED_MOTION;
    Focal_setAccessibility(t->ui, preferences);
    Focal_setReducedMotion(t->ui, reduced_motion);
    /* The frames provider says whether its display moves between changes. */
    Focal_setStillFrames(t->ui, FM_FocalFrames_still());
    if (t->mounted != component || t->laid_out.opening != opening) Focal_invalidate(t->ui);
    compact_when_needed(t);
    transition = Focal_pending(t->ui);
    Focal_layoutFrame(t->ui, component, props, laid_out, now);
    if (Focal_error(t->ui)) {
        /* The arena may have filled with holes: compact, lay out afresh. */
        Focal_clearError(t->ui);
        Focal_LayerTree_compact(&t->tree);
        Focal_invalidate(t->ui);
        Focal_layoutFrame(t->ui, component, props, laid_out, now);
        if (Focal_error(t->ui)) {
            const char *name = Focal_errorName(t->ui);
            FM_FocalHostProvider_text(name ? name : "FocalUI layout failed", 0);
            t->error = FM_FOCAL_ERROR_LAYOUT_COLLECT;
            WRITE(layout_failed_unshown, t->mounted != component || t->laid_out.opening != opening);
        note_layout_failure(t->ui);
        }
    }
    if (transition || Focal_pending(t->ui)) FM_FOCAL_OBSERVE(transition);
    /* Placement can change the current section after the rail was declared.
     * Keep one more frame scheduled so its final highlight reaches the screen. */
    if (!t->error) {
        t->mounted = component;
        t->laid_out.opening = opening;
    }
    t->pending = Focal_pending(t->ui) || FM_FocalHost__contentRevision != laid_out;
    return 1;
}

/* Lazy lists prefetch one row per placement pass. Finish those passes at the
 * same frozen motion timestamp before the incoming screen draws. A root that
 * declares nothing has nothing to settle: no pass will present its flights,
 * and the next step's record phase ends their lifetime. */
static void settle_transition_layout(struct FM_FocalToolkit *t, unsigned int now)
{
    unsigned int pass = 0;
    while (!t->error && Focal_Presentation_waiting(t->ui)) {
        if (!Focal_placementPending(t->ui) && !Focal_placementPendingNextFrame(t->ui) &&
            FM_FocalHost__contentRevision == Focal_rootRevision(t->ui)) return;
        if (pass++ == TOOLKIT_LAYERS) {
            t->error = FM_FOCAL_ERROR_LAYOUT_COLLECT;
            FM_FocalHost_layoutFailureName = "settle_transition_layout.passes";
            ++FM_FocalHost_layoutFailures;
            return;
        }
        if (!run_frame(t, now)) return;
    }
}

/* Publish the layout and the toolkit's frame pass to drawing, under the
 * tree claim. */
static void commit(struct FM_FocalToolkit *t)
{
    t->committed = t->laid_out;
    t->committed.pass = Focal_captureFrame(t->ui);
    WRITE(animations_notified, 0);
    {
        /* A started flight moves from the next draw. */
        int moving;
        if (Focal_animationCommit(t->ui, &moving)) t->pending = 1;
        WRITE(animations_moving, moving);
        if (moving) WRITE(animations_waiting, 0);
    }
    enter_stage(FM_FOCAL_STAGE_COMMIT);
    FM_FocalHostStatus.laid_out = t->committed.revision;
}

/* The step after a full press, which goes first, lays out. */
static int make_way(void)
{
    FM_FocalHost_schedule();
    return 1;
}

/* Lay out `prepared` at `now` and commit it. 0 laid out or nothing changed,
 * 1 while a draw or a key holds the tree (its release posts the step
 * again) or when a full press goes first, <0. */
static int lay_out(struct FM_FocalToolkit *t, unsigned int prepared, unsigned int now)
{
    int result, layout_failed = 0, stopped = 0;
    if (t->error) return t->error;
    /* With nothing new to lay out, a flight that ended or one an owner
     * asked for commits alone. */
    if (t->laid_out.revision == prepared && !t->relayout_requested &&
        !FM_FocalFrames_assetsArrived()) {
        if (!READ(animations_notified) && !Focal_animationRequests(t->ui)) return 0;
        WRITE(t->refresh_waiting, 1);
        if (!claim_tree()) return 1;
        t->refresh_waiting = 0;
        commit(t);
        release_tree();
        return 0;
    }
    if (FM_FocalHostProvider_layoutStops()) return make_way();
    WRITE(t->refresh_waiting, 1);
    if (!claim_tree()) return 1;
    t->refresh_waiting = 0;
    if (__sync_lock_test_and_set(&t->relayout_requested, 0)) Focal_invalidate(t->ui);
    result = FM_FocalFrames_layoutBegin();
    if (result == 2) Focal_invalidate(t->ui);
    else if (result > 0) Focal_invalidateMeasurements(t->ui);
    if (result >= 0) {
        FM_FOCAL_OBSERVE(prepare);
        FM_FocalHostProvider_layoutScope(1);
        Focal_layoutBeginFrame(t->ui);
        run_frame(t, now);
        settle_transition_layout(t, now);
        if (Focal_frameStages(t->ui) & FOCAL_FRAME_LAID_OUT) enter_stage(FM_FOCAL_STAGE_LAYOUT);
        if (Focal_frameStages(t->ui) & FOCAL_FRAME_PLACED) enter_stage(FM_FOCAL_STAGE_PLACEMENT);
        FM_FocalHostProvider_layoutScope(0);
        layout_failed = t->error == FM_FOCAL_ERROR_LAYOUT_COLLECT;
        FM_FOCAL_OBSERVE(layout_end, !Focal_layoutLaidOut(t->ui), Focal_layoutLaidOut(t->ui), 0);
        /* A full press that waits for this task comes before the commit and
         * its draw: the next step commits what is laid out here. */
        stopped = !t->error && FM_FocalHostProvider_layoutStops();
        if (layout_failed) result = 0;
        else {
            if (stopped) {
                /* What caused this layout (glyphs that arrived, a language)
                 * may have asked for no new revision: the next step must
                 * still find it uncommitted. */
                t->laid_out.revision = prepared - 1u;
            } else if (!t->error) {
                t->laid_out.revision = prepared;
                commit(t);
            }
            result = FM_FocalFrames_layoutEnd(&t->committed);
            if (stopped && !result) result = make_way();
        }
    }
    if (result >= 0 && !t->error && !stopped) {
        WRITE(layout_skipped, 0);
        WRITE(layout_draw_blocked, 0);
    } else if (result >= 0 && layout_failed) {
        unsigned int skipped = READ(layout_skipped) + 1u;
        WRITE(layout_skipped, skipped);
        if (skipped < FM_FOCAL_LAYOUT_SKIP_LIMIT && !READ(layout_failed_unshown)) {
            /* Skip this frame, keep the picture on the display and lay out
             * afresh at the next step. Nothing half built is drawn or
             * published, and the toolkit forgets its partial layout. */
            Focal_clearError(t->ui);
            Focal_invalidate(t->ui);
            WRITE(layout_draw_blocked, 1);
            WRITE(layout_frame_wanted, 1);
            t->relayout_requested = 1;
            t->pending = 1;
            t->error = 0;
            result = 1;
            FM_FocalHost_schedule();
        } else {
            /* At the limit, or before anything of this opening was shown, the
             * -111 error stays and fails the host as before. The next open
             * starts with a fresh count. */
            WRITE(layout_skipped, 0);
            WRITE(layout_draw_blocked, 0);
            WRITE(layout_frame_wanted, 0);
        }
    }
    release_tree();
    return result ? result : t->error;
}

void FM_FocalHost_signal(uint32_t mask)
{
    struct FM_FocalToolkit *t = FM_FocalHost__toolkit;
    if (t) Focal_signal(t->ui, mask);
}

void FM_FocalEngine_forgetDrawn(void) { requested_revision = 0; }

int FM_FocalEngine_setScreenSize(unsigned int width, unsigned int height)
{
    struct FM_FocalToolkit *t = FM_FocalHost__toolkit;
    if (!t || !width || !height) return 0;
    unsigned int layout_width = width, layout_height = height;
    FM_FocalHost_layoutSize(&layout_width, &layout_height);
    if (t->tree.layers[0].model.width == (float)layout_width &&
        t->tree.layers[0].model.height == (float)layout_height)
        return 0;
    /* The screen layer's frame is the layout pass's Clay size. The renderer
     * keeps its own copy for the batch and the band view. */
    set_screen(&t->tree, width, height);
    FM_FocalFrames_setScreenSize(width, height);
    Focal_invalidate(t->ui);
    FM_FocalHost_redraw();
    return 1;
}

void FM_FocalHost_resetMotion(void)
{
    FM_FocalHost_animationRunning = FM_FocalHost_animationTick = 0;
    FM_FocalHost_animationStepping = FM_FocalHost__animationWaits = settle_owed = 0;
}

void FM_FocalEngine_halt(void)
{
    FM_FocalHost_resetMotion();
    touch_frame_pending = 0;
}

static void update_animation(void)
{
    const struct FM_FocalToolkit *t = FM_FocalHost__toolkit;
    uint32_t wake_ms = 0;
    const unsigned int waits = t && !t->error && Focal_motionTime(t->ui, &wake_ms);
    const unsigned int stepping = (t && (t->pending || Focal_pending(t->ui)) && !t->error) ||
        FM_FocalFrames_animating();
    /* The refresh reads the time only after it sees the flag. */
    WRITE(FM_FocalHost__animationWaits, 0);
    WRITE(FM_FocalHost__animationWakeMs, wake_ms);
    WRITE(FM_FocalHost__animationWaits, waits);
    if (READ(FM_FocalHost_animationStepping) && !stepping) WRITE(settle_owed, 1);
    FM_FocalHost_animationStepping = stepping;
    FM_FocalHost_animationRunning = stepping || waits;
}

/* Whether a motion that waited for its time is due a frame. */
static int motion_due(void)
{
    return READ(FM_FocalHost__animationWaits) &&
        FM_Elapsed_reached(FM_FocalHost_timestampMs(), READ(FM_FocalHost__animationWakeMs));
}

/* Input belongs to GL while its surface is shown and a component exists. */
static int interactive(void)
{
    FM_FocalComponent component;
    const void *props;
    if (!FM_FocalHost__toolkit) return 0;
    if (FM_FocalFrames_state() != FM_FOCAL_DISPLAY_RUNNING || FM_FocalFrames_hidden()) return 0;
    declare_root_scoped(&component, &props, 0);
    return component != 0;
}

static void input_dispatched(int taken)
{
    if (taken) {
        /* A key that only moved a focus the toolkit draws posts a frame for
         * motion and placement. Any other taken key may have changed what
         * its handler declares, so the root is laid out again. */
        if (!Focal_eventPlaced(FM_FocalHost__toolkit->ui)) FM_FocalHost__countContent();
        FM_FocalHost_inputApplied();
    }
    FM_FOCAL_OBSERVE(model);
}

/* Output boundaries from the next one to the frame being prepared's own.
 * A requested frame that has not reached the screen is shown at the next
 * boundary, so the frame being prepared waits one period more. */
static unsigned int periods_ahead(void)
{
    return requested_revision != FM_FocalHostStatus.presented;
}

/* The input stage's touches (while the root takes input; a cancellation
 * always), before the step's work. 1 when a gesture closed or handed off
 * the app, or a key holds the tree (the touches wait for the next step). */
static int touch_input(struct FM_FocalToolkit *t)
{
    struct Focal_Event touches;
    const int takes_input = interactive();
    int touched;
    if (!(takes_input ? __sync_lock_test_and_set(&touch_frame_pending, 0) != 0 :
          FM_FocalHost_touchWantsFrame())) return 0;
    WRITE(t->refresh_waiting, 1);
    if (!claim_tree()) {
        if (takes_input) __sync_lock_test_and_set(&touch_frame_pending, 1);
        return 1;
    }
    t->refresh_waiting = 0;
    enter_stage(FM_FOCAL_STAGE_INPUT);
    touched = FM_FocalHost_touchFrame(periods_ahead(), &touches);
    if (touched) (void)Focal_dispatch(t->ui, &touches);
    release_tree();
    if (!touched || !takes_input) return 0;
    /* A touch its handler declared quiet (Focal_quietEvent) and that
     * queued nothing has no frame to present: during a finger swipe the
     * playback page moves only its picture plane, and a frame per touch
     * laid out and drew an unchanged overlay 15 to 40 times a second
     * (camera read 2026-12-09). */
    if (Focal_eventQuiet(t->ui) && !Focal_pending(t->ui)) return 0;
    /* Present the gesture's motion. Actions that change the view
     * invalidate it when they change their component's state. */
    FM_FocalHost_inputApplied();
    FM_FOCAL_OBSERVE(model);
    return !interactive();
}

/* Layout at the frame's presentation time, and a draw request for the
 * revision it captured. */
static void layout(void)
{
    struct FM_FocalToolkit *t;
    int result, takes_input;
    unsigned int periods = periods_ahead();
    unsigned int prepared, now;
    if ((result = FM_FocalEngine_create())) {
        if (result < 0) FM_FocalHost_fail(result);
        return;
    }
    t = FM_FocalHost__toolkit;
    takes_input = interactive();
    if (__sync_lock_test_and_set(&FM_FocalHost_animationTick, 0)) FM_FocalHost__countChange();
    prepared = FM_FocalHostStatus.requested;
    if (!takes_input || !FM_FocalFrames_presentationTime(periods, &now)) now = 0;
    result = lay_out(t, prepared, now);
    if (result < 0) { FM_FocalHost_fail(result); return; }
    update_animation();
    /* Placement ran the app's callbacks: it may close or hand off. */
    if ((takes_input && !interactive()) || result) return;
    /* Setting callbacks can invalidate the view during layout. Publish the
     * revision actually captured, leaving the newer revision pending. A
     * frame after a skipped one asks for its draw even without a new revision. */
    if (requested_revision != prepared || READ(layout_frame_wanted)) {
        requested_revision = prepared;
        WRITE(layout_frame_wanted, 0);
        FM_FocalFrames_requestFrame();
    }
}

static void deliver_overflow(void);

/* ---- Warm apps ---------------------------------------------------------- */

void FM_FocalEngine_customChanged(void)
{
    __sync_lock_test_and_set(&custom_changed, 1);
    FM_FocalFrames_invalidate();
    FM_FocalHost_schedule();
}

/* The app's first layout makes the toolkit storage it keeps while it stays
 * mounted (every component record, the navigation pool): that storage
 * belongs to the mount, not to whichever session is running when the first
 * layout happens to run. Lay the app out once here, on this stack. A draw
 * holding the tree leaves it to the step the mount scheduled. */
static void prime_layout(void)
{
    struct FM_FocalToolkit *t;
    int result;
    if (!FM_FocalHost__scene.attached || FM_FocalHost_failed() || FM_FocalHost_tearingDown()) return;
    if ((result = FM_FocalEngine_create())) {
        if (result < 0) FM_FocalHost_fail(result);
        return;
    }
    t = FM_FocalHost__toolkit;
    /* The display is hidden while the app is warm: no presentation time. */
    if ((result = lay_out(t, FM_FocalHostStatus.requested, 0)) < 0)
        FM_FocalHost_fail(result);
}

static int mount(unsigned int key)
{
    int result = warm_mount_scoped();
    if (result > 0) FM_FocalHost_schedule();
    else if (result < 0) FM_FocalHost_fail(result);
    else {
        warm_key = key;
        FM_FocalHost_redraw();
        prime_layout();
    }
    return result;
}

/* Stock owns the display under a warm page. The app mounts and lays out at its
 * entry key (FM_FocalHost_mountWarm), not here: a hidden layout ran on the UI
 * task ahead of the messages that finish stock's own display changes, and
 * DISP/BACK, which stock ignores until its change completes, lost presses. */
static int warm_hidden(void)
{
    return WARM && FM_FocalFrames_hidden();
}

int FM_FocalHost_warmAtStart(void)
{
    return WARM && FM_FocalHost__toolkit && WARM->mounted() && WARM->start_key() == warm_key;
}

void FM_FocalHost_warmAdopt(void)
{
    if (WARM && WARM->mounted()) warm_key = WARM->start_key();
}

int FM_FocalEngine_frameDrawn(void)
{
    const unsigned int laid_out = FM_FocalHostStatus.laid_out;
    return FM_FocalHost__toolkit && laid_out && requested_revision == laid_out &&
        FM_FocalFrames_drawn() == laid_out;
}

int FM_FocalHost_warmCurrent(void)
{
    return FM_FocalHost__toolkit &&
        FM_FocalFrames_drawn() == FM_FocalHostStatus.requested;
}

static int mount_result;
static void mount_on_stack(void *unused)
{
    int result;
    (void)unused;
    result = FM_FocalHost_contextUsable() ? FM_FocalEngine_create() : 1;
    if (result) { mount_result = result; return; }
    mount_result = warm_start_mount_scoped();
}

int FM_FocalHost_mountWarm(void)
{
    if (!WARM || FM_FocalHost__onHostStack()) return 1;
    FM_FocalHost__runOnHostStack(mount_on_stack);
    return mount_result;
}

static int present_result;
static void present_on_stack(void *current)
{
    present_result = FM_FocalHost_show();
    if (!present_result && current) FM_FocalFrames_present();
}

int FM_FocalHost_presentWarm(void)
{
    int current = FM_FocalHost_warmCurrent();
    FM_FocalHost__runOnInputStack(present_on_stack, current ? (void *)1 : 0);
    return present_result;
}

/* Change sources. A setting lays the root out again; a new language lays
 * out every layer, since glyph metrics change. */
void FM_FocalEngine_settingsApplied(void)
{
    unsigned int current = FM_FocalHost_language();
    if (FM_FocalHost__toolkit) {
        Focal_signal(FM_FocalHost__toolkit->ui, FM_FOCAL_CHANGE_SETTINGS);
        if (Focal_pending(FM_FocalHost__toolkit->ui)) FM_FocalHost_schedule();
    }
    if (!FM_FocalHost__scene.attached) return;
    if (current != language) {
        language = current;
        if (WARM && (WARM->changes & FM_FOCAL_CHANGE_LANGUAGE) && FM_FocalHost__toolkit)
            __sync_lock_test_and_set(&FM_FocalHost__toolkit->relayout_requested, 1);
    }
    if (WARM && (WARM->changes & (FM_FOCAL_CHANGE_SETTINGS | FM_FOCAL_CHANGE_LANGUAGE))) {
        warm_changed();
        __sync_fetch_and_or(&layout_sources, LAYOUT_SOURCE_SETTINGS);
        FM_FocalHost_changed();
    }
}

/* UILIB: stock drew a frame. Until GL is open each one asks whether stock's
 * fonts are ready; afterwards, a warm page whose starting state moved, or
 * whose frame is not drawn, takes a step. */
static void stock_frame_call(void *unused)
{
    (void)unused;
    if (WARM && WARM->retire) WARM->retire();
}

void FM_FocalEngine_stockFrame(void)
{
    int result;
    FM_FocalDisplay__stockFrame();
    if (FM_FocalHost__scene.attached && FM_FocalDisplay__changed()) FM_FocalHost_schedule();
    FM_FocalHost__contextStockFrame();
    if (!FM_FocalHost__scene.attached || FM_FocalHost_failed() || FM_FocalHost_tearingDown() ||
        !FM_FocalHost_contextUsable()) return;
    if (!FM_FocalHost__toolkit && FM_FocalHost__onDemand()) {
        if (FM_FocalHost__standby()) FM_FocalHost_schedule();
        return;
    }
    if (FM_FocalHost__toolkit) {
        Focal_signal(FM_FocalHost__toolkit->ui, FM_FOCAL_CHANGE_STOCK);
        /* A stock frame wakes subscribed work, not hidden animation or layout. */
        if (Focal_workPending(FM_FocalHost__toolkit->ui)) FM_FocalHost_schedule();
    }
    if (FM_FocalFrames_state() == FM_FOCAL_DISPLAY_CLOSED) {
        FM_FocalHost_schedule(); return;
    }
    if (!WARM) return;
    if (!FM_FocalHost__toolkit && (result = FM_FocalEngine_create())) {
        if (result < 0) FM_FocalHost_fail(result);
        return;
    }
    Focal_step(FM_FocalHost__toolkit->ui, stock_frame_call, 0);
}

/* Work and observation both read the laid-out toolkit. A draw holding it
 * will post another step when it releases its claim. */
enum record_phase_mode {
    RECORD_PHASE_WORK,
    RECORD_PHASE_OBSERVE,
    RECORD_PHASE_RESET,
};

static int record_phase(enum record_phase_mode mode)
{
    struct FM_FocalToolkit *t = FM_FocalHost__toolkit;
    FM_FocalComponent component;
    const void *props;
    unsigned int opening;
    WRITE(t->refresh_waiting, 1);
    if (!claim_tree()) return 0;
    t->refresh_waiting = 0;
    if (mode == RECORD_PHASE_OBSERVE) FM_FOCAL_OBSERVE(observing);
    declare_root_scoped(&component, &props, &opening);
    if (!component && t->mounted) {
        /* Nothing is declared. End its lifetime without requesting a draw;
         * the session can keep the already presented hardware frame. */
        Focal_reset(t->ui);
        t->mounted = 0;
        t->pending = 0;
    }
    if (!FM_FocalHost_failed() && component &&
        component == t->mounted && opening == t->laid_out.opening) {
        if (mode == RECORD_PHASE_OBSERVE) Focal_runObservers(t->ui);
        else if (mode == RECORD_PHASE_WORK) {
            Focal_signal(t->ui, FM_FOCAL_CHANGE_FRAME);
            Focal_runWork(t->ui, FM_FocalHost_timestampMs());
        }
    }
    release_tree();
    return 1;
}

/* Drain renderer jobs before releasing the layout hooks' storage. The
 * host/input stacks remain available to run the registered callbacks. */
static int retire_runtime_storage(int yield_when_busy)
{
    struct FM_FocalToolkit *t = FM_FocalHost__toolkit;
    /* The display is still closing. Step again, or the storage waits for
     * whatever posts the next step (X-T20: about 3 s after DISP/BACK, with
     * stock's shooting display held back until then). */
    if (!FM_FocalFrames_released()) {
        if (yield_when_busy) {
            FM_FocalHost_wait(1);
            FM_FocalHost_schedule();
        }
        return 1;
    }
    if (t) {
        if (!claim_tree()) { FM_FocalHost_schedule(); return 1; }
        Focal_reset(t->ui);
        Focal_animationRelease(t->ui);
        t->mounted = 0;
        release_tree();
    }
    if (FM_FocalFrames_releaseStorage()) {
        if (yield_when_busy) {
            FM_FocalHost_wait(1);
            FM_FocalHost_schedule();
        }
        return 1;
    }
    FM_FocalHost__toolkit = 0;
    requested_revision = 0;
    FM_FocalHostStatus.laid_out = FM_FocalHostStatus.presented = 0;
    if (t) {
        FM_FocalHostProvider_release(t->clay_memory);
        FM_FocalHostProvider_release(t);
    }
    return 0;
}

static void release_failed_storage(void)
{
    FM_FocalComponent component;
    const void *props;
    if (!FM_FocalHost_failed()) return;
    FM_FocalHost__component(&component, &props, 0);
    if (!component && !retire_runtime_storage(1)) FM_FocalHost__failureRetired();
}

/* An on-demand open can meet a heap the host's own screen has just filled
 * (X-T20: stock's menu opens beneath the page at the same key). A refused
 * toolkit buffer is retried for up to TOOLKIT_RETRY_MS, a few ticks apart,
 * before the open fails; each attempt frees what it took. */
#define TOOLKIT_RETRY_MS 1000u
static unsigned int toolkit_retry_since, toolkit_retrying;
volatile unsigned int FM_FocalHost_toolkitRetries[2]; /* attempts, opens rescued */

static int retry_toolkit_refusal(int result)
{
    unsigned int now;
    if (result != FM_FOCAL_ERROR_SPARE_MEMORY || !FM_FocalHost__onDemand() ||
        FM_FocalHost_tearingDown()) {
        toolkit_retrying = 0;
        return 0;
    }
    now = FM_FocalHost_timestampMs();
    if (!toolkit_retrying) {
        toolkit_retrying = 1;
        toolkit_retry_since = now;
    }
    if (FM_Elapsed_waited(now, toolkit_retry_since, TOOLKIT_RETRY_MS)) {
        toolkit_retrying = 0;
        return 0;
    }
    ++FM_FocalHost_toolkitRetries[0];
    FM_FocalHost_wait(2);
    FM_FocalHost_schedule();
    return 1;
}

static void toolkit_created(void)
{
    if (toolkit_retrying) ++FM_FocalHost_toolkitRetries[1];
    toolkit_retrying = 0;
}

static int prepare_on_demand_display(void)
{
    FM_FocalComponent component;
    int result;
    const enum FM_FocalDisplayState state = FM_FocalFrames_state();
    FM_FocalHost__component(&component, 0, 0);
    if (!component) {
        toolkit_retrying = 0;
        if (FM_FocalHost__toolkit || state != FM_FOCAL_DISPLAY_CLOSED) {
            FM_FocalEngine_halt();
            FM_FocalHost_close();
            retiring_storage = retire_runtime_storage(1);
        }
        return 0;
    }
    /* The native GL context can grow a shared driver buffer on its first
     * make-current. Let it do so before the page extends the stock heap. */
    if (state == FM_FOCAL_DISPLAY_CLOSED) {
        if (!FM_FocalHost_language()) return 0;
        result = FM_FocalFrames_open();
        if (result >= 0) return 0;
    } else if (state == FM_FOCAL_DISPLAY_RUNNING) {
        result = FM_FocalEngine_create();
        if (result == 0) toolkit_created();
        if (result >= 0) return result == 0;
        if (retry_toolkit_refusal(result)) return 0;
    } else if (state == FM_FOCAL_DISPLAY_FAILED) {
        result = FM_FocalFrames_error();
    } else {
        return 0;
    }
    FM_FocalHost_fail(result);
    retiring_storage = retire_runtime_storage(1);
    return 0;
}

static void observe_updated(void *unused)
{
    (void)unused;
    FM_FocalHost__updated();
}

static FM_FOCAL_SHARED volatile unsigned int motion_active;
int FM_FocalHost_motionActive(void) { return READ(motion_active) != 0; }

/* The open page runs a motion on its own timer. */
static int page_paces(void)
{
    const struct FM_FocalPage *page = FM_FocalHost__scene.page;
    return page && page->root->paced && page->root->paced();
}

static void render_step(enum FM_FocalStep result)
{
    if (result == FM_FOCAL_HOLD_FRAME) {
        release_failed_storage();
        return;
    }
    if (warm_waits_for_quiet()) return;
    /* The glyph worker can schedule this step while the root is idle. */
    const unsigned int cause = (result == FM_FOCAL_LAYOUT) |
        (requested_revision != FM_FocalHostStatus.requested || READ(FM_FocalHost_animationTick) != 0) << 1 |
        (READ(touch_frame_pending) != 0) << 2 |
        (Focal_pending(FM_FocalHost__toolkit->ui) != 0 || motion_due() ||
         READ(animations_notified) || Focal_animationRequests(FM_FocalHost__toolkit->ui)) << 3 |
        (FM_FocalFrames_assetsArrived() != 0) << 4;
    if (cause) {
        WRITE(FM_FocalHost_layoutCause, cause | __sync_fetch_and_and(&layout_sources, 0u) << 8);
        layout();
    }
    WRITE(motion_active, READ(FM_FocalHost_animationStepping) || motion_due() || page_paces());
    if (record_phase(RECORD_PHASE_OBSERVE)) Focal_step(FM_FocalHost__toolkit->ui, observe_updated, 0);
    release_failed_storage();
}

void FM_FocalEngine_step(void *unused)
{
    struct host_step_call call = {FM_FOCAL_IDLE};
    const int on_demand = FM_FocalHost__onDemand();
    int result;
    (void)unused;
    step_stages = 0;
    FM_FocalHostStages.step_count = 0;
    ++FM_FocalHostStages.steps;
    FM_FocalHostProvider_maintain();
    if (FM_FocalHost__stepError() && !FM_FocalHost_failed()) FM_FocalHost_fail(FM_FocalHost__stepError());
    FM_FocalDisplay__follow();
    if (!FM_FocalHost_tearingDown() && (FM_FocalHost__contextStep() || FM_FocalDisplay_held())) return;
    if (retiring_storage) {
        retiring_storage = retire_runtime_storage(1);
        if (retiring_storage) return;
    }
    if (on_demand && FM_FocalHost_tearingDown()) {
        if (FM_FocalHost__teardownStep())
            retiring_storage = retire_runtime_storage(1);
        return;
    }
    if (on_demand && !FM_FocalHost__toolkit && !FM_FocalHost_failed()) {
        enter_stage(FM_FOCAL_STAGE_WORK);
        call.result = FM_FocalHost__step();
        if (prepare_on_demand_display()) render_step(call.result);
        return;
    }
    if (FM_FocalHost_failed() && !FM_FocalHost__toolkit) {
        if (FM_FocalHost_tearingDown()) (void)FM_FocalHost__teardownStep();
        else (void)FM_FocalHost__step();
        release_failed_storage();
        return;
    }
    /* A session that never created its toolkit (installed but never shown)
     * closes through the app's own stop, without allocating one to tear down. */
    if (FM_FocalHost_tearingDown() && !FM_FocalHost__toolkit) {
        (void)FM_FocalHost__teardownStep();
        return;
    }
    if ((result = FM_FocalEngine_create())) {
        if (result < 0 && !retry_toolkit_refusal(result)) {
            FM_FocalHost_fail(result);
            release_failed_storage();
        }
        return;
    }
    toolkit_created();
    deliver_overflow();
    if (FM_FocalHost_tearingDown()) {
        (void)FM_FocalHost__teardownStep();
        (void)record_phase(RECORD_PHASE_RESET);
        return;
    }
    if (FM_FocalFrames_state() == FM_FOCAL_DISPLAY_FAILED &&
        !FM_FocalHost_failed())
        FM_FocalHost_fail(FM_FocalFrames_error());
    if (__sync_lock_test_and_set(&custom_changed, 0)) FM_FocalHost_redraw();
    if (!on_demand && !FM_FocalHost_failed() && !FM_FocalHost_tearingDown() &&
        (FM_FocalFrames_state() == FM_FOCAL_DISPLAY_CLOSED))
        (void)FM_FocalFrames_open();
    if (touch_input(FM_FocalHost__toolkit)) return;
    if (!record_phase(RECORD_PHASE_WORK)) return;
    enter_stage(FM_FOCAL_STAGE_WORK);
    Focal_step(FM_FocalHost__toolkit->ui, root_step_call, &call);
    if (on_demand && !FM_FocalHost_failed() && !prepare_on_demand_display()) return;
    if (call.result == FM_FOCAL_IDLE && warm_hidden()) return;
    render_step(call.result);
}

/* Work that waited for a frame or for input runs again. A moving owner keeps
 * the frame task alive until its callback reports that it is done. */
static void retry_waiting_work(void)
{
    if (!FM_FocalHost__scene.attached || !interactive()) return;
    if (requested_revision != FM_FocalHostStatus.requested ||
        READ(FM_FocalHost__overflowRead) != READ(FM_FocalHost__overflowWrite) || READ(FM_FocalHost_animationStepping))
        FM_FocalHost_schedule();
}

void FM_FocalHost_gpuProgress(void) { retry_waiting_work(); }
void FM_FocalHost_presented(void)
{
    retry_waiting_work();
    /* The last moving frame is on screen and nothing newer is wanted: step
     * the settling frame, through the same tick an animating refresh sets. */
    if (FM_FocalHost__scene.attached && interactive() && !READ(FM_FocalHost_animationStepping) &&
        requested_revision == FM_FocalHostStatus.requested &&
        __sync_lock_test_and_set(&settle_owed, 0)) {
        __sync_lock_test_and_set(&FM_FocalHost_animationTick, 1);
        FM_FocalHost_schedule();
    }
}

/* A stationary overlay may have no pending output boundary. Wake its UI
 * task when the touch task publishes a report; the UI task owns the reader. */
void FM_FocalEngine_touchWake(void)
{
    if (!FM_FocalHost__scene.attached || !FM_FocalHost_touchWantsFrame()) return;
    __sync_lock_test_and_set(&touch_frame_pending, 1);
    FM_FocalHost_schedule();
}

/* Output IRQ: publish flags and post one bounded frame step. Touch producers
 * wake the reader; while a finger is down every refresh posts a step, so
 * recognizer deadlines are checked. Animation shares this clock, including
 * boundaries where the previous render is still busy or the pixels did not
 * change. A motion waiting for its time posts nothing until that time. */
FM_FOCAL_SHARED volatile unsigned int FM_FocalHost__boundaries;

void FM_FocalEngine_outputBoundary(void)
{
    int touch;
    (void)__sync_fetch_and_add(&FM_FocalHost__boundaries, 1u);
    if (!FM_FocalHost__scene.attached || FM_FocalHost_failed()) return;
    if (!interactive()) return;
    touch = FM_FocalHost_touchWantsFrame();
    if (touch) __sync_lock_test_and_set(&touch_frame_pending, 1);
    const int animating = READ(FM_FocalHost_animationStepping) || motion_due();
    if (animating) __sync_lock_test_and_set(&FM_FocalHost_animationTick, 1);
    if (touch || animating) FM_FocalHost_schedule();
    if (READ(animations_notified) && !READ(FM_FocalHost_animationStepping)) FM_FocalHost_schedule();
    if (READ(animations_moving) || animation_wake_due()) FM_FocalFrames_requestFrame();
}

int FM_FocalHost__motion(unsigned int *wait_ms)
{
    const unsigned int now = FM_FocalHost_timestampMs();
    unsigned int wait = ~0u, later;
    if (!FM_FocalHost__scene.attached || FM_FocalHost_failed() || !interactive()) return 0;
    if (READ(FM_FocalHost_animationStepping) || READ(animations_moving) || READ(animations_notified)) wait = 0;
    if (READ(FM_FocalHost__animationWaits)) {
        later = FM_Elapsed_remaining(now, READ(FM_FocalHost__animationWakeMs));
        if (later < wait) wait = later;
    }
    if (READ(animations_waiting)) {
        later = FM_Elapsed_remaining(now, READ(animations_wake_ms));
        if (later < wait) wait = later;
    }
    *wait_ms = wait;
    return wait != ~0u;
}

/* ---- Keys --------------------------------------------------------------- */

/* Key events that arrived while the frame step or a draw held the tree, for
 * the next step. FM_FocalHost_inputOverflowCount counts them: stock's UI loop
 * reads keys only between the UI task's jobs, so the count stays zero unless
 * something re-enters that loop during a frame step. When it is full, a dial
 * turn adds its detents to the newest queued turn of the same dial; any other
 * event is dropped. */
#define HOST_OVERFLOW_EVENTS 8u
FM_FOCAL_SHARED static struct Focal_Event overflow[HOST_OVERFLOW_EVENTS];
FM_FOCAL_SHARED unsigned int FM_FocalHost_inputOverflowCount;
FM_FOCAL_SHARED unsigned int FM_FocalHost_inputDroppedCount;

/* A full queue dropped an event of the page's: counted and logged. It stays
 * the page's: left to stock, an UP under an open menu moved stock's own menu. */
static void input_dropped(const struct Focal_Event *event)
{
    ++FM_FocalHost_inputDroppedCount;
    FM_FocalHostProvider_text("FocalUI input dropped",
                               ((unsigned int)event->kind << 16) | event->key);
}

/* The toolkit's answer for one event; a key its full waiting table dropped
 * is counted here. On the host stack, with the tree claimed. */
static int toolkit_dispatch(struct Focal_Event *event)
{
    struct Focal_UI *ui = FM_FocalHost__toolkit->ui;
    const unsigned int dropped = Focal_droppedEvents(ui);
    const int taken = Focal_dispatch(ui, event);
    if (Focal_droppedEvents(ui) != dropped) input_dropped(event);
    return taken;
}
/* The frame step, on the host stack: the overflow's events in order. One
 * that finds a draw holding the tree waits for its release. */
static void deliver_overflow(void)
{
    unsigned int read;
    int taken;
    while ((read = READ(FM_FocalHost__overflowRead)) != READ(FM_FocalHost__overflowWrite)) {
        struct Focal_Event event = overflow[read % HOST_OVERFLOW_EVENTS];
        WRITE(FM_FocalHost__toolkit->refresh_waiting, 1);
        if (!claim_tree()) return;
        FM_FocalHost__toolkit->refresh_waiting = 0;
        WRITE(FM_FocalHost__overflowRead, read + 1u);
        enter_stage(FM_FOCAL_STAGE_INPUT);
        taken = toolkit_dispatch(&event);
        release_tree();
        input_dispatched(taken);
    }
}

static struct Focal_Event *dispatching;
static int dispatch_taken;
static void dispatch_on_stack(void *unused)
{
    (void)unused;
    dispatch_taken = toolkit_dispatch(dispatching);
    release_tree();
    input_dispatched(dispatch_taken);
}

/* Queue an event for the next frame step; 0 when there is no room. */
static int queue_overflow(const struct Focal_Event *event)
{
    const unsigned int write = READ(FM_FocalHost__overflowWrite);
    const unsigned int pending = write - READ(FM_FocalHost__overflowRead);
    if (pending < HOST_OVERFLOW_EVENTS &&
        !(FM_FocalHost__faults && FM_FocalHost__faults->queue &&
          FM_FocalHost__faults->queue(2u, pending))) {
        overflow[write % HOST_OVERFLOW_EVENTS] = *event;
        WRITE(FM_FocalHost__overflowWrite, write + 1u);
        return 1;
    }
    return pending &&
        Focal_eventAddTurn(&overflow[(write - 1u) % HOST_OVERFLOW_EVENTS], event);
}

int FM_FocalHost_dispatch(struct Focal_Event *event)
{
    if (!FM_FocalHost__toolkit) return 0;
    /* Queued input goes first: a release must not overtake its press. */
    if (FM_FocalHost__onHostStack() || READ(FM_FocalHost__overflowRead) != READ(FM_FocalHost__overflowWrite) || !claim_tree()) {
        ++FM_FocalHost_inputOverflowCount;
        if (!queue_overflow(event)) input_dropped(event);
        FM_FocalHost_schedule();
        return 1;
    }
    dispatching = event;
    FM_FocalHost__runOnHostStack(dispatch_on_stack);
    /* Taken input posted its layout; handlers that leave input to stock
     * post any work they started themselves. */
    return dispatch_taken;
}

int FM_FocalHost_dispatchOnStep(struct Focal_Event *event)
{
    int taken;
    if (!FM_FocalHost__toolkit) return 0;
    if (READ(FM_FocalHost__overflowRead) != READ(FM_FocalHost__overflowWrite) || !claim_tree()) return -1;
    enter_stage(FM_FOCAL_STAGE_INPUT);
    taken = toolkit_dispatch(event);
    release_tree();
    input_dispatched(taken);
    return taken;
}
