#ifndef FOCAL_UI_H
#define FOCAL_UI_H

/* The toolkit's core: a frame
 * step that lays out what changed and advances motion, component state kept by
 * element id, input routed through the layer tree's responder chain, and
 * focus. Components (scroll view, lazy list, panels) are built on it; the app
 * composes components. Nothing here knows about menus.
 *
 * A frame runs three phases, as UIKit's run loop does:
 *   layout  the root component, when its revision changed (sublayers laid out
 *           alone follow their own revisions);
 *   motion  every owner that asked for motion sets layer properties for the
 *           frame's time (scroll offsets, slides, fades); it never lays out;
 *   place   owners that asked to be placed add, lay out alone, position and
 *           remove their hosted sublayers (a list's cells), as UIKit's
 *           layoutSubviews. Every owner is placed after a pass that declares
 *           it. */

#include <stdint.h>
#include <stddef.h>
#include "../../layer-layout/include/focal_layer_layout.h"
#include "../../layer/include/focal_layer_tree.h"
#include "focal_gesture.h"
#include "../../motion/include/focal_animation_table.h"

/* Owners one pass may declare, and owners queued for motion or placement. */
#define FOCAL_PASS_OWNERS 16u
#define FOCAL_QUEUE 16u
/* Owners whose motion waits for a time (Focal_startMotionAt). */
#define FOCAL_TIMED_MOTIONS 8u
/* Owners whose motion waits for the next presented frame. */
#define FOCAL_PRESENTATION_WAITS 4u
/* Keys held for a focus target that is not laid out yet. */
#define FOCAL_WAITING_EVENTS 4u
/* Open-addressed component records. The runtime layer tree has 192 slots;
 * this power-of-two table leaves room for one record per lazy-list row and
 * other live components at the same time. */
#define FOCAL_RECORDS 256u

/* A zero-initialized table of the toolkit's that assumes zero content for the life of the mod. An
 * X-Processor 4 SD card build links it where stock never writes: the bulk region of a body that retains
 * it, else the data region the SD card loads. Nothing draws before that is cleared. Elsewhere it is
 * ordinary zeroed storage. */
#ifdef XP4_TARGET
#define FOCAL_BULK_TABLE(name) __attribute__((section(".x70mod.data_region_late." #name)))
#else
#define FOCAL_BULK_TABLE(name)
#endif

/* Device-independent input. Keys and the dial become directions, activate,
 * back and adjust, delivered through the responder chain. Other keys the app
 * names (the shutter, playback) arrive as FOCAL_KEY, which components pass
 * on to their ancestors. Touches arrive as one touch frame per display
 * refresh, which the recognizers that components attached interpret
 * (focal_gesture.h). */
/* The dial an event came from (Focal_Event.dial). */
enum { FOCAL_DIAL_NONE = 0, FOCAL_DIAL_FRONT = 1, FOCAL_DIAL_REAR = 2 };

enum Focal_EventKind {
    FOCAL_MOVE,       /* direction */
    FOCAL_ACTIVATE,
    FOCAL_BACK,
    FOCAL_ADJUST,     /* amount: signed dial steps */
    FOCAL_TOUCHES,    /* touches: this refresh's touch frame */
    FOCAL_KEY,        /* key: an app's key the toolkit does not interpret */
    FOCAL_POINTER_HOVER, /* pointer hover: coordinates and inside are by value */
    /* Feedback for a held activation key. DOWN visits the focused owner
     * without bubbling. UP returns to the owner that handled DOWN. The host
     * sends FOCAL_ACTIVATE separately to perform the control's action. */
    FOCAL_ACTIVATE_DOWN,
    FOCAL_ACTIVATE_UP,
};

enum Focal_Direction { FOCAL_UP, FOCAL_DOWN, FOCAL_LEFT, FOCAL_RIGHT };

struct Focal_Event {
    uint8_t kind;      /* enum Focal_EventKind */
    uint8_t direction; /* enum Focal_Direction */
    int16_t amount;
    uint16_t key;      /* FOCAL_KEY: the app's code for the key */
    /* The dial a FOCAL_ADJUST/FOCAL_MOVE came from: FOCAL_DIAL_NONE for a key,
     * FOCAL_DIAL_FRONT/REAR for that dial's detents. */
    uint8_t dial;
    uint8_t priority_only; /* route only to the priority subtree */
    double time_ms; /* wrapping millisecond clock, retaining its fractional part */
    /* Filled in by routing: the focused layer the event was delivered to
     * first, and the focused element. */
    uint16_t layer;
    uint32_t element;
    const struct Focal_TouchFrame *touches;
    float pointer_x, pointer_y;
    uint8_t pointer_inside;
    uint8_t held;     /* a held key's repeat, not a press of its own */
};

struct Focal_UI;
typedef int (*Focal_WorkFn)(void *state);

/* A responder: the component that owns a layer handles events that reach it.
 * `layer` is the owned layer. Return nonzero when handled; an unhandled event
 * goes to the owner of the nearest ancestor layer that has one. */
typedef int (*Focal_Responder)(void *state, uint16_t layer,
                                const struct Focal_Event *event);

/* Motion: set layer properties for `now_ms`. Return 0: a motion that goes
 * on asks the animation table for a flight (Focal_animate) or a later run
 * (Focal_startMotionAt). Nonzero runs it again next frame, for an owner that
 * steps a motion of its own; debug builds refuse one that also asked for
 * layout (Focal_relayout). */
typedef int (*Focal_Motion)(void *state, uint16_t layer,
                             double now_ms);

/* Placement: add, lay out (Focal_LayerLayout_host), position and remove the
 * owned layer's hosted sublayers. Return 0; work left for the next frame
 * (one cell per frame beyond the visible ones) asks for it with
 * Focal_setNeedsPlaceNextFrame. Nonzero places it again next frame. */
typedef int (*Focal_Place)(void *state, uint16_t layer,
                            double now_ms);

/* Per tree slot: who owns the layer's events, motion and placement. Valid
 * while `id` is the slot's layer id. */
struct Focal_Owner {
    uint32_t id;
    Focal_Responder respond;
    Focal_Motion move;
    Focal_Place place;
    void *state;
};

/* Cleanup: releases what a component holds when its state record is
 * reclaimed (Focal_onCleanup). */
typedef void (*Focal_Cleanup)(void *state);

/* A captured tree's pass, retained through asynchronous drawing and scanout.
 * Only capture changes its sequence; later layout passes leave it intact. */
struct Focal_FramePass {
    uint32_t sequence;
    uint8_t waiting;
    volatile uint32_t drawn, presented;
    /* Scanout can run in an IRQ without floating-point state. */
    uint32_t presented_ms;
};

/* Set up the toolkit on a layer tree whose root layer (slot 0) exists, with
 * the screen's size as its frame. `owners` has one entry per tree slot and
 * The toolkit installs its own pass_end hook over `hooks`. Supply the
 * allocator with Focal_setAllocator before the first component declaration.
 * Return 0 on success. */
int Focal_init(struct Focal_UI *ui, struct Focal_LayerTree *tree,
                struct Focal_Owner *owners, void *clay_memory,
                uint32_t max_elements, struct Focal_LayerMemo *roots,
                const struct Focal_LayerLayoutHooks *hooks);
/* Host storage for the opaque toolkit handle. */
size_t Focal_storageSize(void);
struct Focal_UI *Focal_create(void *storage, size_t capacity);
/* Host diagnostics and layout state queries. */
int Focal_error(const struct Focal_UI *ui);
void Focal_clearError(struct Focal_UI *ui);
int Focal_layoutError(const struct Focal_UI *ui);
int Focal_layoutLaidOut(const struct Focal_UI *ui);
uint32_t Focal_layoutPasses(const struct Focal_UI *ui);
uint32_t Focal_rootRevision(const struct Focal_UI *ui);
uint32_t Focal_frameSequence(const struct Focal_UI *ui);
uint32_t Focal_focusLayer(const struct Focal_UI *ui);
uint32_t Focal_focusElement(const struct Focal_UI *ui);
int Focal_placementPending(const struct Focal_UI *ui);
int Focal_placementPendingNextFrame(const struct Focal_UI *ui);
uint32_t Focal_Gesture_hitElement(const struct Focal_UI *ui);
uint32_t Focal_GestureAttachment_count(const struct Focal_UI *ui);
uint32_t Focal_pendingOwnerCount(const struct Focal_UI *ui);
void Focal_layoutBeginFrame(struct Focal_UI *ui);
void Focal_setGestureObserver(struct Focal_UI *ui,
                                 Focal_GestureObserver observer,
                                 void *context);

/* Forget everything below the root layer: its sublayers, every owner, state
 * record, attached recognizer, queued motion and placement, the gesture in
 * progress and focus. The next frame lays the root out afresh. */
void Focal_reset(struct Focal_UI *ui);
/* Lease state belonging to a subtree to its retained root. The toolkit keeps
 * each record's original scope and owner while the subtree is renamed. */
void Focal_suspendSubtree(struct Focal_UI *, uint16_t subtree, uint32_t retained_id);
void Focal_resumeSubtree(struct Focal_UI *, uint32_t retained_id);

/* Lay out everything again at the next frame, keeping state, owners and
 * focus: the root, every root sublayer and every hosted layer as its owner
 * places it. For a change no revision reports (glyph metrics that were
 * estimated). */
void Focal_invalidate(struct Focal_UI *ui);

/* Set the active page's presentation policy. Timed navigation and panel
 * transitions finish immediately when reduced motion is enabled. */
void Focal_setReducedMotion(struct Focal_UI *ui, int reduced);
/* Host preferences apply to the whole UI, including components with their
 * own theme. Changing them invalidates retained layout. */
enum Focal_Accessibility {
    FOCAL_REDUCED_MOTION = 1u << 0,
    FOCAL_REDUCED_TRANSPARENCY = 1u << 1,
    FOCAL_INCREASED_CONTRAST = 1u << 2,
    FOCAL_FORCED_COLORS = 1u << 3,
};
struct Focal_AccessibilityPreferences {
    unsigned int flags;
    uint32_t canvas_rgb, text_rgb; /* Forced palette, packed 0xRRGGBB. */
};
void Focal_setAccessibility(struct Focal_UI *ui, struct Focal_AccessibilityPreferences preferences);
unsigned int Focal_accessibility(void);

/* Display pixels per layout point for this render target. */
#ifdef __EMSCRIPTEN__
double Focal_displayDensity(void);
#else
static inline double Focal_displayDensity(void) { return 1.0; }
#endif
/* The host's forced-color Canvas and CanvasText. */
enum Focal_AccessibilityColor { FOCAL_ACCESSIBILITY_CANVAS, FOCAL_ACCESSIBILITY_TEXT };
Clay_Color Focal_accessibilityColor(enum Focal_AccessibilityColor color);

/* Say whether the display draws a frame only when something changed. Such a
 * display has no frame clock: nothing gives a motion later frames to move
 * in, and its frames carry no time to move by. A scroll that a key, a reveal
 * or a request starts is then at its target at once, where it would have
 * come to rest. A finger's scroll is not changed. Off until set. */
void Focal_setStillFrames(struct Focal_UI *ui, int still);

/* Whether motion, placement or a relayout (Focal_relayout) is queued:
 * another frame must follow. A motion waiting for its time
 * (Focal_startMotionAt) is not: Focal_motionTime reports it. */
int Focal_pending(const struct Focal_UI *ui);
/* Whether the event last dispatched did nothing but move a focus the
 * toolkit draws itself (a list's or a group's focus decoration): the
 * decoration is placed and nothing is laid out. Any other taken event may
 * have changed what its handler declares. */
int Focal_eventPlaced(const struct Focal_UI *ui);
/* Keys a full waiting table dropped since boot (Focal_dispatch); wraps. */
unsigned int Focal_droppedEvents(const struct Focal_UI *ui);
/* Work the toolkit has done since boot, for frame telemetry and the frame
 * log, which read the difference between two frames. Each count wraps. */
struct Focal_FrameWork {
    unsigned int layer_passes;
    /* Slots visited by linear lookups in the layer tree and record table. */
    unsigned int table_slots;
    /* Refreshes the renderer held back for glyphs or icons still arriving. */
    unsigned int held_frames;
    /* Layer steps composed into maps: stale layers composed, frame maps read. */
    unsigned int map_steps;
};
extern struct Focal_FrameWork Focal_frameWork;
/* Called by a handler while an event is dispatched: what it did changes
 * nothing the toolkit draws (a host moves its own plane from the state the
 * handler kept), so a touch it took needs no frame unless motion, placement
 * or a relayout is queued. Without it every taken touch posts a frame. */
void Focal_quietEvent(void);
/* Whether a handler of the event last dispatched called Focal_quietEvent. */
int Focal_eventQuiet(const struct Focal_UI *ui);
/* Whether registered component work is due or has received a wake signal. */
int Focal_workPending(const struct Focal_UI *ui);
/* Host signal bits wake matching component work on a later frame step. */
void Focal_signal(struct Focal_UI *ui, uint32_t mask);

/* One frame at `now_ms`: lay out the root component into slot 0 when it or
 * `revision` differs from the last frame's, then run motion, then placement.
 * Return nonzero when the tree may have changed (a frame must be drawn) or
 * motion or placement continues (another frame follows). */
int Focal_frame(struct Focal_UI *ui, Focal_LayerComponent root,
                 const void *props, uint32_t revision, double now_ms);
/* Read laid-out component state after the frame. Content observations
 * finish before a summary can read them. Neither changes the view. */
enum Focal_ObserveOrder { FOCAL_OBSERVE_CONTENT, FOCAL_OBSERVE_SUMMARY };
typedef void (*Focal_ObserveFn)(void *state);
void Focal_observe(void *state, enum Focal_ObserveOrder order, Focal_ObserveFn fn);
void Focal_runObservers(struct Focal_UI *ui);
/* Runtime-owned phases. Work runs before the session's step, and
 * registered observers read the tree after layout. */
void Focal_runWork(struct Focal_UI *ui, double now_ms);
int Focal_layoutFrame(struct Focal_UI *ui, Focal_LayerComponent root,
                       const void *props, uint32_t revision, double now_ms);
typedef void (*Focal_StepFn)(void *context);
void Focal_step(struct Focal_UI *ui, Focal_StepFn step, void *context);
/* A layer tree is installed. A layout-only Clay pass can still use the
 * current Focal_UI for identity and theme through Focal_step. */
int Focal_hasContext(void);
/* Nonzero while a frame pass lays out, moves or places, and another number
 * each pass; 0 outside one (events, work, drawing). A reader of slow state
 * can keep what it read under this number: nothing it kept outlives the pass. */
uint32_t Focal_framePass(void);

/* Route an event: a touch frame goes to the recognizers; the others go to
 * the focused layer and from there up the responder chain, which ends at the
 * root layer's owner (Focal_ownRoot). With nothing focused they go to the
 * root layer's owner alone. A key for a focus target the next layout
 * declares waits for that layout and counts as handled; FOCAL_KEY never
 * waits. Once FOCAL_WAITING_EVENTS wait, a dial turn adds to the newest
 * waiting turn of that dial and any other key is dropped and counted
 * (Focal_droppedEvents): it is still this UI's key, so it is handled, never
 * left to what is under the UI (an UP left to stock's menu
 * under an open menu). Return nonzero when a responder handled it (a touch
 * frame returns 1): the toolkit's answer whether the key is taken. Not
 * during a frame. */
/* During root layout, give a sibling subtree first refusal on keys. Its
 * responders run from front to back before the focused chain outside it.
 * Pass zero to clear the priority subtree. */
void Focal_prioritizeLayer(uint32_t layer_id);

int Focal_dispatch(struct Focal_UI *ui, struct Focal_Event *event);
/* Add a FOCAL_ADJUST to `newest`, a queued turn of the same dial; 0 when
 * either is not such a turn or the sum does not fit. */
int Focal_eventAddTurn(struct Focal_Event *newest, const struct Focal_Event *event);
int Focal_dispatchCurrent(struct Focal_Event *event);

/* A route changed. Deliver subsequent actions through the focus chain once
 * the next layout has declared it. Does not move focus from the old route. */
void Focal_waitForLayout(void);

/* Run `fn` on the next frame step and after matching signals while it returns
 * nonzero. Work belongs to the FOCAL_STATE record and ends when it returns
 * zero or that record is reclaimed. Register from a component pass or input
 * callback. */
void Focal_work(void *state, uint32_t wake, Focal_WorkFn fn);
/* Register the same work, starting with the first matching signal. */
void Focal_workOnSignal(void *state, uint32_t wake, Focal_WorkFn fn);
/* Peak live attachments; the table grows to hold them. */
uint32_t Focal_GestureAttachment_peak(const struct Focal_UI *ui);
/* Peak installed owners; capacity is the layer tree's slot count. */
uint32_t Focal_Owner_peak(const struct Focal_UI *ui);
uint32_t Focal_Owner_capacity(const struct Focal_UI *ui);

/* The size of the screen the toolkit lays out: its root layer. */
Clay_Dimensions Focal_screenSize(void);
double Focal_nowMs(void);
uint32_t Focal_focusedLayer(void);
Clay_Dimensions Focal_measureText(Clay_StringSlice text,
                                   Clay_TextElementConfig *config);
/* Nonzero when a text measured since the frame began used an estimate, because a
 * glyph's metrics had not arrived; it grows with each one, so two readings tell
 * whether the texts between them did. The frame is laid out again once they
 * have: a component that keeps a measurement does not keep that one. */
int Focal_measureEstimated(void);
/* A component that sizes or places its layers by such an estimate asks to be built again when the
 * glyphs arrive: otherwise only the layers whose own text was estimated are laid out again. */
void Focal_remeasureOnArrival(void);
/* Text a component expects to show soon, in `config`'s font and size: its
 * glyphs are prepared after those the screen draws, ahead of need. 0 when it
 * was not queued (the queue is full, or there is nothing to prepare it):
 * a caller that must have it asks again on a later layout. */
int Focal_prefetchText(Clay_StringSlice text, const Clay_TextElementConfig *config);
uint16_t Focal_Layer_index(uint32_t id);
/* Last committed display-list revision; zero before content is published or
 * when the layer is absent. Position and other property changes do not advance it. */
uint32_t Focal_Layer_contentRevision(uint32_t id);
float Focal_Layer_width(uint32_t id);
/* The last placed layer frame in screen coordinates, including scroll and
 * ancestor transforms. Returns zero before the layer is placed. */
int Focal_Layer_bounds(uint32_t id, Clay_BoundingBox *out);
/* The last placed frame in another layer's content coordinates. */
int Focal_Layer_boundsIn(uint32_t id, uint32_t space, Clay_BoundingBox *out);
/* The screen rectangle available through a layer's clipping ancestors. */
int Focal_Layer_clipBounds(uint32_t id, Clay_BoundingBox *out);
void Focal_Layer_position(uint16_t layer, float *x, float *y);
void Focal_reflectLayer(uint16_t layer);
/* During motion or placement: an owned layer's opacity, 0 to 1. */
void Focal_setLayerOpacity(uint16_t layer, float opacity);
/* The active tree and the stable id of a layer slot, during UI callbacks. */
struct Focal_LayerTree *Focal_layerTree(void);
uint32_t Focal_layerId(uint16_t index);
/* During motion or placement: an owned layer's frame. The frame is in its
 * parent's content coordinates; placement may resume from a finger without
 * waiting for another layout pass. */
void Focal_setLayerFrame(uint16_t layer, float x, float y, float width,
                         float height);
/* During motion or placement: the layer's offset from its frame. */
void Focal_setLayerPosition(uint16_t layer, float x, float y);
/* During motion or placement: the layer's scale, about its own center. */
void Focal_setLayerScale(uint16_t layer, float scale_x, float scale_y);
/* The same about a point in the layer's local coordinates. */
void Focal_setLayerScaleAbout(uint16_t layer, float scale_x, float scale_y,
                              float anchor_x, float anchor_y);
void Focal_invalidateCurrent(void);
/* Glyph metrics arrived: remeasure only passes that used estimates. Hosted
 * cells are refreshed by their host's placement without declaring the app. */
void Focal_invalidateMeasurements(struct Focal_UI *ui);

/* During a component's layout: make the component the owner of the layer
 * with element id `layer_id`, declared in this pass. It is placed after the
 * pass. */
void Focal_own(uint32_t layer_id, Focal_Responder respond,
                Focal_Motion move, Focal_Place place, void *state);

/* During the root component's layout: its responder for the root layer, the
 * last in every chain and the target of events while nothing is focused
 * (the app's key policy). */
void Focal_ownRoot(Focal_Responder respond, void *state);

/* During a component's layout: run `cleanup` with `state` (a FOCAL_STATE
 * record) when the record is reclaimed: after the first
 * pass of its layer that does not declare it, when its layer is gone, or at
 * Focal_reset. Registering again replaces it. The toolkit error is set when
 * `state` is not a live record, or when its cleanup is running. */
void Focal_onCleanup(void *state, Focal_Cleanup cleanup);

/* Lay out again at the next frame the layer whose pass declared state
 * record `state`, for a declaration that changes without an app revision (a
 * dismissed presentation stops declaring its content). Not for records of
 * hosted layers. */
void Focal_relayout(const void *state);

/* The renderer captures each pass it draws (Focal_captureFrame) and reports
 * it drawn and presented. A flight that starts at the frame showing it
 * (FOCAL_FLIGHT_AT_PRESENTATION) asks for that pass's presentation:
 * Focal_Presentation_waiting until it is presented. */
/* Capture under the tree claim, after layout. The returned pass belongs to
 * the toolkit and stays valid until the next capture. One renderer builds,
 * draws and presents it before capturing another. Draw reports its sequence
 * once; presentation uses that same pass even if layout has moved on.
 * Reset cancels its acknowledgment without changing the captured pass. */
const struct Focal_FramePass *Focal_captureFrame(struct Focal_UI *ui);
/* What the frame passes since Focal_layoutBeginFrame did: laid the root out,
 * ran queued motion or placement callbacks. */
enum Focal_FrameStages { FOCAL_FRAME_LAID_OUT = 1u, FOCAL_FRAME_PLACED = 2u };
unsigned int Focal_frameStages(const struct Focal_UI *ui);

/* ---- Animations (../../MOTION.md) ----------------------------------------
 * An owner's animations are records in the toolkit's animation table, named
 * by the owner's layer and a small channel number. The owner asks once for a
 * flight and for the layer properties its value drives; from the next commit
 * the draw moves them at every presented frame, with no owner code and no
 * UI step. The owner sets its layers' model values to where the flight ends:
 * what the model holds is shown once the flight rests. When a flight comes
 * to rest, or its value leaves a watched range, the owner's motion runs once
 * in a later UI step; a FOCAL_FLIGHT_FOLLOWED flight also runs it once per
 * presented frame while it moves. The tables exist only while a record does.
 * Called from an owner's callbacks, during layout or from an event handler;
 * `layer` is the owner's layer index. */
/* Fluid Kit's Layout flies five values for each of its 24 item tracks, and
 * its height, on its one owned layer. */
#define FOCAL_ANIMATION_CHANNELS 128u
/* Fly; 0, or -1 when the table refused it, or has no room for more (the owner's layers stay at their
 * model values). A channel without a record needs FOCAL_FLIGHT_SET_VALUE. */
int Focal_animate(uint16_t layer, unsigned int channel, const struct Focal_Flight *flight);
/* Drive `property` of the layer with element id `target` from the channel's
 * value: clamp(offset + scale * value, minimum, maximum); minimum > maximum
 * is no clamp. Replaces the channel's binding of the same layer and
 * property. */
int Focal_animationBind(uint16_t layer, unsigned int channel, uint32_t target,
                        enum Focal_AnimatedProperty property, float offset, float scale,
                        float minimum, float maximum);
/* Run the owner's motion once, in a later UI step, when the channel's value
 * leaves below..above; again only after the next call. -1 without a record. */
int Focal_animationWatch(uint16_t layer, unsigned int channel, float below, float above);
/* Drop every binding of the channel. */
void Focal_animationUnbind(uint16_t layer, unsigned int channel);
/* Give up the channel's record and its bindings at the next commit. */
void Focal_animationRemove(uint16_t layer, unsigned int channel);
/* The channel as the last commit saw it (WAITING once a flight was asked
 * for since); 0 without a record. */
int Focal_animationValue(uint16_t layer, unsigned int channel, struct Focal_AnimationValue *out);
/* The channel as the draw will show it in the frame presented at `at_ms`
 * (Focal_AnimationTable_valueAt); 0 without a record. A follower reads this
 * in its `move`, with the time `move` is given: the frame it prepares. */
int Focal_animationValueAt(uint16_t layer, unsigned int channel, double at_ms,
                           struct Focal_AnimationValue *out);
/* A group number for flights that rest together (struct Focal_Flight,
 * `group`), taken once an animation flies with it; 0 when none is free and
 * the flights then rest each on its own. */
uint8_t Focal_animationGroup(void);
/* Stop the channel where the draw shows it, now: both tables at rest on
 * that value, nothing of the stopped flight reported later. Writes the
 * value and the velocity it had (either may be null); 0 without a record.
 * The owner sets its model properties from the value: a finger catches a
 * moving list at exactly what is shown. */
int Focal_animationStop(uint16_t layer, unsigned int channel, float *value, float *velocity);

/* The runtime's side, under the presentation claim. Commit hands the model
 * table's requests to the draw and queues the owners of finished, watched
 * and followed records; nonzero when it queued one, and *moving whether a
 * committed record is not at rest. Step advances every
 * record to `now_ms` and writes the bound properties through `apply`. */
int Focal_animationCommit(struct Focal_UI *ui, int *moving);
struct Focal_AnimationStep Focal_animationStep(struct Focal_UI *ui, double now_ms,
                                               Focal_AnimationApply apply, void *context);
/* The apply for a step: write one property of the layer with `layer_id` in
 * the struct Focal_LayerTree `tree`. */
void Focal_animationApplyLayer(void *tree, uint32_t layer_id, uint8_t property, float value);
/* Whether the model table has requests for the next commit. */
int Focal_animationRequests(const struct Focal_UI *ui);
/* Free both tables, once no draw can step them (the toolkit's end). */
void Focal_animationRelease(struct Focal_UI *ui);
void Focal_frameDrawn(struct Focal_UI *ui, uint32_t sequence);
void Focal_framePresented(struct Focal_UI *ui, uint32_t now_ms);
/* Whether a flight waits for a pass to be presented. */
int Focal_Presentation_waiting(const struct Focal_UI *ui);
/* Whether an owner's motion waits for the next presented frame
 * (Focal_startMotionWhenPresented). Any task: the host steps a frame after
 * the next presentation it reports, and none before on these owners' account. */
int Focal_presentationAwaited(const struct Focal_UI *ui);

/* Run the owner's motion from the next motion phase on, or its placement in
 * the next placement phase (this frame's, when asked during it). */
void Focal_startMotion(uint16_t layer);
/* Run the owner's motion at the first frame at or after `at_ms` (a hold, a
 * delay, a blink's plateau), with no frame before then on its account: the
 * owner returns 0 from the motion that asks. One time per layer: asking
 * again replaces it and Focal_startMotion cancels it. The motion may still
 * run earlier, when something else starts it, so it reads the frame's time
 * and asks again. */
void Focal_startMotionAt(uint16_t layer, double at_ms);
/* 1 and the earliest time a motion waits for, on the frame clock; 0 when
 * none waits. The host steps a frame at or after that time. Focal_pending
 * does not count a waiting motion: no frame is due before its time. */
int Focal_motionTime(const struct Focal_UI *ui, uint32_t *at_ms);
/* Run the owner's motion in the first frame after the next frame is
 * presented, with no frame before then on its account: the owner returns 0
 * from the motion that asks. For a wait on the screen, such as a last frame
 * that must show before its underlay goes. Something else may start the
 * motion earlier, so it checks what it waits for and asks again. */
void Focal_startMotionWhenPresented(uint16_t layer);
void Focal_setNeedsPlace(uint16_t layer);
/* Background placement after this toolkit frame (e.g. offscreen prefetch). */
void Focal_setNeedsPlaceNextFrame(uint16_t layer);

/* Focus element `element`, whose key events go first to the owner of the
 * layer with id `layer_id`. Owners read Focal_focused during layout,
 * motion and placement; the owners of the layers losing and taking focus are
 * placed again. */
void Focal_focus(uint32_t layer_id, uint32_t element);
/* Restore input focus to a retained screen without placing its already
 * rendered decoration. Its next declaration schedules placement normally. */
void Focal_restoreFocus(uint32_t layer_id, uint32_t element);
int Focal_focused(uint32_t element);

/* An element id derived from `parent` and `index` (a list's cells), never 0. */
uint32_t Focal_childID(uint32_t parent, uint32_t index);

/* ---- Identity and component state --------------------------------------- */

/* Clang's capability analysis (the Linux kernel's thread-safety model) proves
 * that FOCAL_STATE and FOCAL_ID run inside a component block. The attribute
 * is empty for compilers without it. */
#if defined(__clang__) && defined(__has_attribute)
#if __has_attribute(requires_capability)
#define FOCAL_CAPABILITY(...) __attribute__((__VA_ARGS__))
#else
#define FOCAL_CAPABILITY(...)
#endif
#else
#define FOCAL_CAPABILITY(...)
#endif

/* The capability a component block holds. Each block carries its own object,
 * so nested blocks acquire distinct capabilities; the string names the kind
 * of capability in diagnostics. */
struct FOCAL_CAPABILITY(capability("focal_scope")) Focal_ScopeCapability {
    int unused;
};

/* The current identity scope: within a layer's pass it starts as the layer's
 * id; FOCAL_COMPONENT and FOCAL_KEYED hash into it for their block. */
uint32_t Focal_scope(struct Focal_ScopeCapability *capability)
    FOCAL_CAPABILITY(requires_capability(*capability));
/* The same scope without the state capability: element names only. */
uint32_t Focal_scopeID(void);
struct Focal_ScopeMark {
    struct Focal_ScopeCapability capability;
    uint32_t scope, pass;
    const char *name;
};
struct Focal_ScopeMark Focal_scopeEnter(struct Focal_ScopeCapability *capability,
                                        uint32_t key, Clay_String name)
    FOCAL_CAPABILITY(acquire_capability(*capability));
void Focal_scopeLeave(struct Focal_ScopeMark mark);
void Focal__scopeExit(struct Focal_ScopeMark *mark)
    FOCAL_CAPABILITY(release_capability(mark->capability));
Clay_ElementId Focal_id(uint32_t scope, Clay_String label);
Clay_ElementId Focal_idIndexed(uint32_t scope, Clay_String label, uint32_t index);
uint32_t Focal_scopeKeyed(uint32_t scope, uint32_t key);
/* The component an identity error names, or 0. */
const char *Focal_errorName(const struct Focal_UI *ui);

/* The theme context. FocalUI carries the theme without reading it: the
 * components library defines struct Focal_Theme. FOCAL_THEME(theme) { }
 * makes `theme` current for everything declared inside it; a memo or hosted
 * layer lays out with the theme current where it was declared, and a change
 * of theme lays it out again. Focal_theme() is 0 when none is current. */
struct Focal_Theme;
struct Focal_ThemeMark { const void *previous; };
const struct Focal_Theme *Focal_theme(void);
struct Focal_ThemeMark Focal_themeEnter(const struct Focal_Theme *theme);
void Focal_themeLeave(struct Focal_ThemeMark mark);
void Focal__themeExit(struct Focal_ThemeMark *mark);
#define FOCAL_THEME(theme) \
    for (int focal__themeOnce = 1; focal__themeOnce; focal__themeOnce = 0) \
        for (struct Focal_ThemeMark focal__theme \
                 __attribute__((cleanup(Focal__themeExit))) = Focal_themeEnter(theme); \
             focal__themeOnce; focal__themeOnce = 0)

/* A component's body: its state, names and nested components belong to
 * hash(parent scope, Name). The cleanup variable leaves the scope on every
 * exit, including `return`, `break` and `goto`. */
#define FOCAL_COMPONENT(Name) \
    for (int focal__once = 1; focal__once; focal__once = 0) \
        for (struct Focal_ScopeMark focal__mark \
                 __attribute__((cleanup(Focal__scopeExit))) = \
                 Focal_scopeEnter(&focal__mark.capability, \
                                  0, CLAY_STRING(#Name)); \
             focal__once; focal__once = 0)
static inline struct Focal_ScopeMark Focal__scopeEnterKey(
    struct Focal_ScopeCapability *capability, uint32_t key)
    FOCAL_CAPABILITY(acquire_capability(*capability))
{
    return Focal_scopeEnter(capability, key, (Clay_String){0});
}
static inline struct Focal_ScopeMark Focal__scopeEnterName(
    struct Focal_ScopeCapability *capability, const char *name)
    FOCAL_CAPABILITY(acquire_capability(*capability))
{
    int32_t length = 0;
    while (name[length]) ++length;
    return Focal_scopeEnter(capability, 0, (Clay_String){
        .isStaticallyAllocated = true, .length = length, .chars = name});
}
#define FOCAL__SCOPE_ENTER_KEY(capability, key) \
    __builtin_choose_expr(__builtin_classify_type(key) == 5, \
        Focal__scopeEnterName((capability), \
                              (const char *)(uintptr_t)(key)), \
        Focal__scopeEnterKey((capability), \
                             (uint32_t)(uintptr_t)(key)))
/* A key added to the scope: around a loop body, or the same component more
 * than once under one parent. The key is an integer, or a string literal
 * that also names the scope in identity errors (`FOCAL_KEYED("wifi")`); a
 * component macro takes it first (`FOCAL_GROUP_ROW("wifi", ...)`). */
#define FOCAL_KEYED(key) \
    for (int focal__keyedOnce = 1; focal__keyedOnce; focal__keyedOnce = 0) \
        for (struct Focal_ScopeMark focal__keyed \
                 __attribute__((cleanup(Focal__scopeExit))) = \
                 FOCAL__SCOPE_ENTER_KEY(&focal__keyed.capability, (key)); \
             focal__keyedOnce; focal__keyedOnce = 0)
/* A name scoped under the current component. */
#define FOCAL_ID(label) \
    Focal_id(Focal_scopeID(), CLAY_STRING(label))
#define FOCAL_IDI(label, index) \
    Focal_idIndexed(Focal_scopeID(), CLAY_STRING(label), (uint32_t)(index))

/* During a component's layout: its record of type T for this call site, zeroed
 * on first use and kept while the scope requests it each pass of its layer.
 * 0 when the allocator fails (the toolkit error is set).
 *
 * A record lives from the first pass that declares it until it is reclaimed:
 * at the end of the first pass of its layer that does not declare it, when
 * its layer leaves the tree, or at Focal_reset. Reclaiming runs its cleanup
 * (Focal_onCleanup) and frees its memory.
 *
 * A component copies the data its record keeps. A declaration can use its
 * record as callback context while that declaration lives; the toolkit
 * retires the callback with the declaration or the record. Use cleanup
 * to release resources acquired outside the toolkit before the record ends.
 * Text a component declares is read when the pass's commands are stored,
 * after the component returns: a string in a stack frame or by-value props
 * must be copied with Focal_text (focal_layout_text.h) before Clay sees it.
 * Host C checks run with AddressSanitizer, which reports a kept pointer used
 * after its record is freed.
 */
#define FOCAL_STATE(T) ((T *)({                                                \
    static const char focal__site;                                            \
    Focal_record(&focal__mark.capability, &focal__site, sizeof(T)); }))
void *Focal_record(struct Focal_ScopeCapability *capability, const void *site,
                   unsigned int bytes)
    FOCAL_CAPABILITY(requires_capability(*capability));
/* Where records come from (stock's malloc on the camera). Before use. */
void Focal_setAllocator(struct Focal_UI *ui, void *(*allocate)(unsigned int bytes),
                        void (*release)(void *block));
uint32_t Focal_Record_peak(const struct Focal_UI *ui);

#endif
