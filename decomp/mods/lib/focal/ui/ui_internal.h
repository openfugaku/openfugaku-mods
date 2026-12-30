#ifndef FOCAL_UI_INTERNAL_H
#define FOCAL_UI_INTERNAL_H

#include "include/focal_ui.h"
#include "focal_transition.h"

/* The push state a navigation stack or presentation publishes, first in the
 * toolkit record under its element id. The magic tells Focal_PushState_at
 * that the record is one of them. */
#define FOCAL_PUSH_RECORD_MAGIC 0x50555348u
struct Focal_PushRecord {
    uint32_t magic;
    struct Focal_PushState state;
};

/* Mechanism-owned id lookups for push observation. Component state itself
 * remains in FOCAL_STATE records. */
const struct Focal_PushState *Focal__Navigation_pushStateAt(uint32_t id);
const struct Focal_PushState *Focal__Presentation_pushStateAt(uint32_t id);

struct Focal_WorkRecord {
    Focal_WorkFn fn;
    uint32_t wake;
    uint8_t due;
};

/* A component's FOCAL_STATE record. The allocation begins with this stable
 * metadata, followed by the aligned state bytes returned to the component. */
struct Focal_Record {
    uint32_t hash;
    uint32_t scope;
    const void *site;
    uint32_t seen_pass;
    uint32_t generation;
    uint32_t layer_id;
    uint32_t saved_scope;
    uint32_t saved_layer_id;
    uint32_t owned_layer_id;
    uint16_t layer;
    uint16_t saved_layer;
    uint16_t bucket;
    uint16_t data_bucket;
    uint32_t bytes;
    uint8_t active;
    uint8_t running;
    uint8_t suspended;
    Focal_Cleanup cleanup;
    struct Focal_WorkRecord work;
    Focal_ObserveFn observer;
    const struct Focal_Theme *theme;
    uint8_t observer_order;
    union {
        uint64_t align;
        void *pointer;
    } data_alignment;
    unsigned char data[];
};

/* Have the next work pass look at what `record` waits for. */
void Focal__noteWork(struct Focal_UI *ui, const struct Focal_Record *record);
/* The FOCAL_STATE record whose data is `data`, or 0. */
struct Focal_Record *Focal__recordOf(struct Focal_UI *ui, const void *data);
struct Focal_Record *Focal__findRecord(struct Focal_UI *ui, uint32_t scope,
                                       const void *site);
int Focal__rekeyRecord(struct Focal_UI *ui, struct Focal_Record *record,
                       uint32_t scope);
void Focal__discardRecord(struct Focal_UI *ui, struct Focal_Record *record);

struct Focal_UI {
    struct Focal_LayerLayout layout;
    void (*after_layout_pass)(struct Focal_LayerLayout *, uint16_t, void *);
    void *after_layout_context;
    struct Focal_LayerTree *tree;
    struct Focal_Owner *owners;
    uint32_t owner_peak;
    Focal_LayerComponent root;
    const void *root_props;
    uint32_t root_revision;
    uint8_t root_valid, reduced_motion;
    uint8_t remeasure; /* a component placed itself by an estimated text width (Focal_remeasureOnArrival) */
    /* Focal_setStillFrames: no frame clock moves a scroll once it started. */
    uint8_t still_frames;
    struct Focal_AccessibilityPreferences accessibility;
    uint32_t focus_element;
    uint32_t focus_layer_id;
    uint32_t activation_layer_id, activation_element;
    uint32_t priority_layer_id;
    struct Focal_Event waiting[FOCAL_WAITING_EVENTS];
    uint8_t waiting_count, waiting_for_layout;
    /* The event being dispatched only moved a focus the toolkit draws. */
    uint8_t event_placed;
    /* A handler of the event being dispatched declared it changed nothing the
     * toolkit draws (Focal_quietEvent). */
    uint8_t event_quiet;
    struct Focal_Gestures gestures;
    struct Focal_Owner pending[FOCAL_PASS_OWNERS];
    uint8_t pending_count;
    uint8_t moving_count, placing_count, next_placing_count;
    uint16_t moving[FOCAL_QUEUE];
    uint16_t placing[FOCAL_QUEUE];
    uint16_t next_placing[FOCAL_QUEUE];
    /* The queue run_queue is draining and the entry it is running; earlier
     * entries already ran in this phase. */
    const uint16_t *running_queue;
    uint8_t running_index;
    double now_ms;
    uint32_t frame_sequence;
    struct Focal_FramePass drawing;
    int error;
    volatile uint32_t signals;
    uint32_t presentation_requested;
    uint8_t presentation_waiting;
    /* Identity scopes and component records (identity.c). */
    uint32_t scope, scope_pass;
    const char *scope_name;
    const char *error_name;
    struct Focal_Record *records[FOCAL_RECORDS];
    /* Reverse membership for callback APIs that receive a data pointer. */
    struct Focal_Record *data_records[FOCAL_RECORDS];
    uint32_t record_count;
    uint32_t record_generation;
    uint16_t record_peak;
    /* Owners waiting for the next presented frame, and whether a presentation
     * was acknowledged since frame() last started them. The count is a word:
     * it is updated atomically, and the emulator models only word-sized
     * exclusive loads and stores. */
    uint16_t presenting[FOCAL_PRESENTATION_WAITS];
    volatile uint32_t presenting_count;
    uint8_t presented_since;
    struct Focal_NavigationState *navigation;
    /* The animation tables while any record exists (animation.c). */
    struct Focal_Animations *animations;
    /* Focal_FrameStages since Focal_layoutBeginFrame. */
    uint8_t frame_stages;
    void *(*allocate)(unsigned int bytes);
    void (*release)(void *block);
    /* After the records: tools read those by offset
     * (tools/focalized_ui/observation.py). */
    uint32_t dropped_events;
    /* The declared scroll views, controls and lazy lists, the one declared
     * last first; each leaves its list when its state is released. */
    struct Focal_ScrollView *scroll_views;
    struct Focal_Control *controls;
    struct Focal_LazyList *lazy_lists;
    /* Owners whose motion starts at a time, and those times (32-bit
     * millisecond counts on the frame clock, which wraps). */
    uint32_t timed_ms[FOCAL_TIMED_MOTIONS];
    uint16_t timed[FOCAL_TIMED_MOTIONS];
    uint8_t timed_count;
    uint8_t framing; /* frame() lays out, moves or places */
    /* What the work records wait for: 1 while one may be due, and every
     * signal one may want. Both may name more than a record still wants,
     * never less; a pass with neither visits no record. */
    uint8_t work_due;
    uint32_t work_wake;
#ifdef X70MOD_DEBUG
    /* The running motion callback asked for layout (Focal_relayout,
     * Focal_invalidate): an error unless that motion has ended. Last, so
     * debug builds keep the offsets tools read. */
    uint8_t motion_relayout;
#endif
};

/* identity.c: records not requested in their layer's pass `pass`, records
 * whose layer is gone, and every record at reset. */
void Focal__reclaimRecords(struct Focal_UI *ui, uint16_t layer, uint32_t pass);
void Focal__reclaimOrphanRecords(struct Focal_UI *ui);
void Focal__retireSubtreeRecords(struct Focal_UI *ui, uint32_t retained_id);
void Focal__releaseRecords(struct Focal_UI *ui);
void Focal__finishReleases(struct Focal_UI *ui);
struct Focal_UI *Focal_current(void);
/* Queue `layer`'s owner for the next motion phase; 1 when queued. */
int Focal__queueMotion(struct Focal_UI *ui, uint16_t layer);
void Focal_contextError(void);
void Focal__trimLazyLists(struct Focal_UI *ui, uint16_t subtree);
/* Scroll the nearest scroll view around the focused group member to show it
 * (focal_scroll_view.h). */
void Focal__revealFocus(struct Focal_UI *ui);
/* Focal_focus, revealing the new focus only with `reveal`: a touch focuses
 * what the finger is on without scrolling it. */
void Focal__focus(struct Focal_UI *ui, uint32_t layer_id, uint32_t element, int reveal);
/* A touch recognizer attached to `attached` won the touch at screen point
 * (x, y) over layer `hit_layer`, its hit region `hit_element`: focus the
 * focus group member under the point when the recognizer is the member's
 * group's own or lies within the member (focal_focus.h). */
void Focal__touchFocus(struct Focal_UI *ui, uint16_t hit_layer, uint32_t hit_element,
                       uint32_t attached, float x, float y);
/* The focused group member's screen extent along an axis, and the nearest
 * edges of the group's other members before and after it: -FOCAL_SPAN_NONE
 * and FOCAL_SPAN_NONE where there are none. 0 when focus is not on a member
 * laid out. */
#define FOCAL_SPAN_NONE 1.0e30f
int Focal__focusedSpan(struct Focal_UI *ui, int horizontal, float *start, float *end,
                       float *before, float *after);
#endif
