#ifndef FOCAL_GESTURE_H
#define FOCAL_GESTURE_H

/* Touches and gesture recognizers.
 *
 * Once per display refresh the host delivers a touch frame: the toolkit reads
 * every new report from the host's input, keeps one touch object per finger
 * and feeds the candidates of the gesture in progress. A gesture is the
 * fingers from the first touch-down to the last lift. Its candidates are the
 * recognizers attached to the element hit at touch-down and to its ancestor
 * layers. Components attach recognizers while laying out and receive their
 * actions; nothing outside this file detects gestures. Recognition is
 * exclusive unless declared otherwise, as in UIKit. Nothing here knows about
 * menus or a particular touch panel. */

#include <stdint.h>
#include "../../motion/include/focal_tracker.h"

struct Focal_UI;

#define FOCAL_FINGERS 2u
/* Reports per finger kept for actions between two frames. */
#define FOCAL_FRAME_SAMPLES 8u
/* Attachment slots allocated first; the table doubles when it is full. */
#define FOCAL_GESTURE_FIRST_ATTACHMENTS 32u
#define FOCAL_GESTURE_CANDIDATES 12u
#define FOCAL_GESTURE_NONE 0xffffu

/* ---- Input ------------------------------------------------------------ */

enum Focal_TouchPhase {
    FOCAL_TOUCH_BEGAN = 1,
    FOCAL_TOUCH_MOVED,
    FOCAL_TOUCH_ENDED,
    FOCAL_TOUCH_CANCELED,
};

/* One report for one finger. `time` is the host's input clock (wrapping
 * counts, params->clock_per_ms per millisecond); `timed` is 0 when that time
 * is an estimate: the position applies, velocity and prediction skip it.
 * Reports of one finger arrive in order: BEGAN, MOVED..., then ENDED or
 * CANCELED. */
struct Focal_TouchReport {
    uint32_t time;
    double time_ms; /* the same moment on the toolkit's millisecond clock */
    float x, y;     /* screen pixels */
    uint8_t finger; /* < FOCAL_FINGERS */
    uint8_t phase;  /* enum Focal_TouchPhase */
    uint8_t timed;
    uint8_t pointer; /* mouse or pen rather than a finger */
    /* Optional stock route, called on BEGAN after hit testing and before
     * recognizer actions. False means the touch-task deadline already released
     * this contact to stock, so this gesture must be ignored. */
    uint8_t stock_contact_held;
    uint32_t stock_contact_identity;
    int (*stock_contact_decide)(void *context, unsigned int identity, int claimed);
    void *stock_contact_context;
};

/* The host's touch source. read: 1 when *out holds the next report, 0 when
 * none is pending, -1 when reports were lost (the gesture is canceled and
 * reading continues). */
struct Focal_TouchInput {
    int (*read)(void *context, struct Focal_TouchReport *out);
    void *context;
};

/* Every tuned constant of touch handling. Distances are screen pixels,
 * velocities pixels per second, times milliseconds. */
struct Focal_GestureParams {
    float clock_per_ms;          /* input clock counts per millisecond */
    float pan_threshold;         /* movement along either axis before a pan begins */
    float tap_movement;          /* distance from touch-down that fails a tap */
    float tap_max_ms;            /* a press this long fails a tap */
    float long_press_ms;         /* a still finger begins a long press (by default) */
    float long_press_slop;       /* distance that fails a long press before it begins */
    float content_touch_delay_ms;/* a scroll view's content is pressed this late */
    float velocity_previous_weight; /* velocity = w u[n-1] + (1 - w) u[n] */
    float velocity_limit;        /* release velocity magnitude cap */
    float release_still_ms;      /* a finger this still before lifting releases at rest */
    float prediction_ms;         /* longest extrapolation past the newest report */
    float edge_width;            /* screen-edge pans start this close to the leading edge */
    float edge_threshold;        /* horizontal movement that begins an edge pan */
    float edge_corridor;         /* vertical movement that fails it at touch-down... */
    float edge_corridor_floor;   /* ...narrowing linearly to this... */
    float edge_corridor_ms;      /* ...after this long */
    float swipe_fraction;        /* a pan ending this fraction of its element along its axis is a swipe */
    float swipe_velocity;        /* or one released this fast */
};

/* What the host delivers once per display refresh (FOCAL_TOUCHES). */
struct Focal_TouchFrame {
    const struct Focal_TouchInput *input;
    const struct Focal_GestureParams *params;
    uint32_t now;          /* input clock as the frame step runs */
    double now_ms;         /* the same moment on the toolkit's clock */
    uint32_t presentation; /* input clock when this frame is shown; 0: unknown */
};

/* ---- Touch objects ---------------------------------------------------- */

struct Focal_TouchSample {
    uint32_t time;
    double time_ms;
    float x, y;
    float velocity_x, velocity_y; /* the finger's velocity after this report */
    uint8_t phase;                /* enum Focal_TouchPhase */
    uint8_t timed;
};

/* One finger from its touch-down to its lift. */
struct Focal_Touch {
    uint8_t phase;                 /* the latest report's phase; 0: no finger */
    uint8_t timed;                 /* the latest report's time is usable */
    uint8_t pointer;
    float x, y, down_x, down_y;    /* screen pixels */
    float previous_x, previous_y;  /* before the latest report */
    uint32_t time, down_time;      /* input clock */
    uint32_t moved_time;           /* the latest report that moved the finger */
    uint8_t moved_timed;           /* and whether its time is usable */
    float predicted_x, predicted_y;/* at this frame's presentation */
    struct Focal_TouchSample samples[FOCAL_FRAME_SAMPLES]; /* since the last frame */
    uint8_t sample_count;
    /* The timed reports along each axis: velocity (px/s) and prediction. */
    struct Focal_Tracker track_x, track_y;
};

/* ---- Recognizers ------------------------------------------------------ */

enum Focal_GestureKind {
    FOCAL_GESTURE_TAP,
    FOCAL_GESTURE_LONG_PRESS,
    FOCAL_GESTURE_PAN,
    FOCAL_GESTURE_EDGE_PAN, /* from the attached element's leading edge */
    FOCAL_GESTURE_HOVER,
    FOCAL_GESTURE_PINCH,
    /* Press feedback observes down, movement, and release. It does not win
     * arbitration, and stops when another recognizer wins. */
    FOCAL_GESTURE_PRESS,
};

enum Focal_GestureFlags {
    /* Pans: a scroll view's delaysContentTouches. Taps on its content are
     * pressed only after content_touch_delay_ms, and neither movement nor
     * press duration fails them; only a recognizer that wins does. */
    FOCAL_GESTURE_DELAYS_CONTENT = 1,
    /* An enclosing pan decides before descendant pans on the same touch. */
    FOCAL_GESTURE_ANCESTOR_PAN_FIRST = 2,
};

#define FOCAL_GESTURE_RECEIVE_HOLDS_CONTENT 2

/* Why an action runs. */
enum Focal_GesturePhase {
    /* At touch-down: return nonzero to take part in the gesture.
     * FOCAL_GESTURE_RECEIVE_HOLDS_CONTENT (a scroll view caught moving)
     * also fails every tap on its content and around it (a sheet's dismiss
     * tap), so the touch only stops it. */
    FOCAL_GESTURE_SHOULD_RECEIVE,
    /* A pan's movement along either axis passed its threshold; the
     * translation gives the direction. Return nonzero to begin; a refused
     * pan fails (a vertical scroll view refuses a horizontal start). */
    FOCAL_GESTURE_SHOULD_BEGIN,
    /* Taps and press feedback: the finger is down on the element (after
     * the content delay), then the press ends. */
    FOCAL_GESTURE_PRESSED,
    FOCAL_GESTURE_UNPRESSED,
    /* Taps. A pressed tap's press ends with it. */
    FOCAL_GESTURE_RECOGNIZED,
    /* Long press, pans and pinch. Press feedback also receives CHANGED. */
    FOCAL_GESTURE_BEGAN,
    FOCAL_GESTURE_CHANGED,
    FOCAL_GESTURE_ENDED,
    FOCAL_GESTURE_CANCELED,
};

/* What an action is told; valid during the call. */
struct Focal_Gesture {
    uint8_t kind;               /* enum Focal_GestureKind */
    uint8_t phase;              /* enum Focal_GesturePhase */
    uint16_t handle;            /* the recognizer */
    uint32_t attached;          /* the element it is attached to */
    uint32_t element;           /* the element hit at touch-down, or 0 */
    uint16_t layer;             /* the layer hit at touch-down */
    float x, y;                 /* the finger now (midpoint for an active pinch), screen pixels */
    float local_x, local_y;     /* that point in the attached element's layer */
    float start_x, start_y;     /* touch-down, screen pixels */
    uint32_t down_time;         /* touch-down, input clock */
    /* Long press and pans: the finger from the recognizer's origin, at the
     * newest report and at this frame's presentation (pans predict the
     * finger there; a long press presents the newest report). */
    float translation_x, translation_y;
    float presented_x, presented_y;
    /* px/s. At ENDED, the release velocity: zero when the finger was still
     * for release_still_ms before lifting. */
    float velocity_x, velocity_y;
    /* Pinch: current distance divided by the distance when the second
     * finger landed. BEGAN is 1; ENDED or CANCELED uses the last sampled
     * positions. Zero for other recognizers. */
    float scale;
    /* At ENDED of a pan: 1 + enum Focal_Direction of its axis when it ended
     * as a swipe (beyond swipe_fraction of the attached element's extent
     * along the axis, or released at swipe_velocity that way), else 0. */
    uint8_t swipe;
    uint32_t time;              /* input clock of the newest report */
    uint32_t moved_time;        /* input clock of the newest report that moved */
    /* The toolkit clock: the report's time for calls a report makes, the
     * frame's for the others. */
    double time_ms;
    /* The primary finger's reports since the previous call, oldest first.
     * Pinch uses both fingers' current positions and has no sample stream. */
    const struct Focal_TouchSample *samples;
    uint8_t sample_count;
};

typedef int (*Focal_GestureAction)(void *context,
                                     const struct Focal_Gesture *gesture);
/* Sees every action call after the action returns, with its result (tests
 * and telemetry); it must not change the toolkit. */
typedef void (*Focal_GestureObserver)(void *context, const struct Focal_Gesture *gesture,
                                        int result);

struct Focal_GestureAttachment {
    uint32_t id;          /* the attached element; 0: a free slot */
    uint32_t layer_id;    /* the declaring layer's id, and its slot */
    uint32_t seen_pass;
    uint16_t layer;
    uint16_t generation;  /* changes when the slot is freed */
    uint8_t kind, flags;
    uint16_t require, together; /* slots, or FOCAL_GESTURE_NONE */
    float duration_ms;          /* long press: its minimum duration; 0: long_press_ms */
    float touch_slop, pointer_slop; /* pan: radial distance, 0: platform threshold */
    Focal_GestureAction action;
    void *context;
};

/* A recognizer taking part in the gesture in progress. */
struct Focal_GestureCandidate {
    uint16_t slot, generation;
    uint8_t depth;       /* in the hit chain: 0 is the hit element */
    uint8_t state;       /* internal */
    uint8_t ready, pressed, waited, delivered;
    uint8_t content;     /* a tap on the content of a scroll view delaying it */
    uint8_t axis;        /* the axis a pan began along: 1 horizontal, 2 vertical */
    int8_t sign;         /* its direction along that axis */
    uint16_t require;    /* candidate index whose failure this one waits for */
    uint16_t together;
    float origin_x, origin_y;
    uint32_t press_time; /* input clock: when a tap is pressed */
    uint32_t ready_time;
};

/* The toolkit's touch state, inside struct Focal_UI. */
struct Focal_Gestures {
    /* From the UI's allocator, `attachment_capacity` slots. A table
     * outgrown while actions are delivered is kept until they finish; one
     * left without attachments, gesture or hover is released. */
    struct Focal_GestureAttachment *attachments, *retired;
    uint16_t attachment_capacity, attachment_peak;
    struct Focal_Touch fingers[FOCAL_FINGERS];
    struct Focal_GestureCandidate candidates[FOCAL_GESTURE_CANDIDATES];
    const struct Focal_GestureParams *params;
    Focal_GestureObserver observe; /* or 0; set by the host, kept by Focal_reset */
    void *observe_context;
    uint32_t now, presentation;
    double call_ms;
    uint32_t hit_element;
    uint16_t hit_layer;
    float pinch_start_squared;
    uint8_t pinch_changed;
    uint8_t candidate_count;
    uint8_t active;       /* a gesture is in progress */
    uint16_t hovered_slot, hovered_generation;
    uint8_t fingers_down;
    uint8_t cancel_requested;
    uint8_t ignoring;     /* canceled: the fingers are ignored until they lift */
    uint8_t current;      /* 1 + the primary finger's sample being processed, or 0 */
    uint8_t primary;      /* the finger whose touch-down began the gesture */
    uint8_t running;      /* the touch frame is delivering actions */
};

/* ---- Attachment (during a component's layout) -------------------------- */

/* Attach a recognizer of `kind` to element `id` (a layer, or a hit region
 * the running pass declares). It is kept while each pass of the declaring
 * layer declares it again, as state records are; the same element and kind
 * keep their handle. Returns the handle, or FOCAL_GESTURE_NONE when the
 * table is full (ui->error is set).
 * A pinch receives the first touch as usual and begins when a second touch
 * lands on the same attachment with a nonzero separation. The first lift
 * ends it, and any remaining contact is ignored until all fingers lift. */
uint16_t Focal_Gesture_attach(uint32_t id, uint8_t kind,
                               uint8_t flags, Focal_GestureAction action,
                               void *context);
/* `waiting` begins or recognizes only after `required` fails. */
void Focal_Gesture_requireFailure(uint16_t waiting,
                                    uint16_t required);
/* `a` and `b` may both recognize. */
void Focal_Gesture_simultaneous(uint16_t a, uint16_t b);
/* A long press begins after `ms` (UILongPressGestureRecognizer's
 * minimumPressDuration). */
void Focal_Gesture_minimumDuration(uint16_t long_press, float ms);
/* Override a pan's activation distance and set its origin at the edge of
 * that radius. Zero for either input leaves the platform default in effect. */
void Focal_Gesture_panSlop(uint16_t pan, float touch, float pointer);

/* ---- Frames and lifecycle --------------------------------------------- */

/* Touch frames are delivered with Focal_dispatch: an FOCAL_TOUCHES event
 * whose `touches` is the frame. The toolkit reads the frame's reports,
 * updates the touch objects and runs the recognizers. */
/* Cancel the gesture in progress: every candidate fails, and those that
 * began are canceled, at once or after the running action returns. The
 * fingers are ignored until they lift. */
void Focal_Gesture_cancel(void);
/* A finger is down. */
int Focal_Touch_down(void);
/* The touch object of finger `index`, or 0 when it is not down. */
const struct Focal_Touch *Focal_Touch(unsigned int index);

/* For the core (ui.c): a touch frame; a pass of layer `index` ended; layers
 * went away; everything is forgotten. */
void Focal_Gesture_frame(struct Focal_UI *ui, const struct Focal_TouchFrame *frame);
void Focal_Gesture_hover(struct Focal_UI *ui, float x, float y, int inside);
void Focal_Gesture_passEnd(struct Focal_UI *ui, uint16_t index, uint32_t pass);
void Focal_Gesture_reclaim(struct Focal_UI *ui);
void Focal_Gesture_reset(struct Focal_UI *ui);

#endif
