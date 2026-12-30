#ifndef FOCAL_SCROLL_PHYSICS_H
#define FOCAL_SCROLL_PHYSICS_H

/* One scrolling viewport over content longer than it: keyboard focus reveals,
 * finger drag with a rubber band past either end, momentum after
 * release and a bounce back into range. Offsets are content pixels from the
 * top; callers decide what is shown and where focus goes.
 *
 * This is the policy (../../MOTION.md, "Who becomes what"): it decides when
 * the offset moves, along which curve, from where and toward what, and asks
 * for that as one flight of the animation table (`flight`, while
 * `requested`). The owner hands the flight to the table, which moves the
 * offset at every drawn frame, and reports what the table shows back
 * (Focal_ScrollPhysics_shown). The indicator's hold and fade is a second
 * flight, of its opacity (Focal_ScrollPhysics_indicatorFlight). */

#include "../../motion/include/focal_animation_table.h"

enum Focal_ScrollPhase {
    FOCAL_SCROLL_REST,
    FOCAL_SCROLL_SPRING,
    FOCAL_SCROLL_DRAG,
    FOCAL_SCROLL_FLING,
    FOCAL_SCROLL_SCRUB,
    FOCAL_SCROLL_FOCUS,
};

struct Focal_ScrollIndicator {
    float position;
    float length;
    float opacity;
};

struct Focal_ScrollPhysics {
    float offset;          /* shown: outside [0, max_offset] while bouncing */
    float velocity;        /* pixels per second */
    float target;          /* where the motion under way rests */
    float max_offset;      /* content length minus viewport length, at least 0 */
    float viewport;        /* viewport length; sets the rubber-band stiffness */
    float scrub_origin;    /* clamped content offset when scrubbing began */
    float drag_origin;     /* unbanded offset when the drag began */
    float drag_translation;
    /* When the offset last stopped changing, on the draw's clock; 0 before
     * it ever moved. The indicator holds from it, then fades. */
    double last_motion_ms;
    /* The draw's step `offset` and `velocity` were read at while moving. */
    double seen_ms;
    /* The flight the offset is to take, waiting for the owner while
     * `requested`; the last one asked for after. */
    struct Focal_Flight flight;
    unsigned char requested;
    unsigned char phase;   /* enum Focal_ScrollPhase */
    unsigned char motion_time_pending; /* moved without a flight; stamped at the next shown */
    unsigned char indicator_hold_extra_ms;
    /* The motion's last frame already showed this much of its end: the
     * indicator's hold starts that much earlier. */
    unsigned char motion_lead_ms;
};

void Focal_ScrollPhysics_reset(struct Focal_ScrollPhysics *view, float offset,
                             float viewport, float content);
void Focal_ScrollPhysics_resize(struct Focal_ScrollPhysics *view, float viewport,
                              float content);
/* The scroll every key, dial and request takes: a 200 ms glide to `offset`,
 * starting at `now_ms`. A motion under way turns toward it from where the
 * draw has it; from farther than a viewport it starts a viewport away. */
void Focal_ScrollPhysics_scrollTo(struct Focal_ScrollPhysics *view, float offset,
                                 double now_ms);
/* Scroll the least distance that shows [start, end], or its start when the
 * range is longer than the viewport. */
void Focal_ScrollPhysics_reveal(struct Focal_ScrollPhysics *view, float start,
                              float end, double now_ms);
/* Reveal an item's frame expanded by margin, carrying remaining fling travel
 * into the focus target. */
void Focal_ScrollPhysics_revealWithInertia(struct Focal_ScrollPhysics *view,
                                           float start, float end,
                                           float margin_px, double now_ms);
/* translation: finger displacement since the drag began, positive downward.
 * A drag begins from the offset shown: the owner stops a moving flight
 * first (Focal_ScrollPhysics_caught). */
void Focal_ScrollPhysics_drag(struct Focal_ScrollPhysics *view, float translation);
/* A drag a pan recognizer already began: the offset follows the finger from
 * the first call, without the touch threshold. */
void Focal_ScrollPhysics_follow(struct Focal_ScrollPhysics *view, float translation);
/* velocity: finger velocity at release in pixels per second, positive downward.
 * Outside the bounds, recover to the same edge without finger momentum. */
void Focal_ScrollPhysics_release(struct Focal_ScrollPhysics *view, float velocity);
void Focal_ScrollPhysics_scrubBegin(struct Focal_ScrollPhysics *view);
/* Translation is measured from the scrub's starting pointer position. */
void Focal_ScrollPhysics_scrub(struct Focal_ScrollPhysics *view,
                             float track_translation, float track_length,
                             float knob_length);
/* velocity: finger velocity at release in pixels per second, positive down;
 * track_length uses the same viewport pixels as the scrub mapping. */
void Focal_ScrollPhysics_scrubEnd(struct Focal_ScrollPhysics *view,
                                 float velocity, float track_length);
/* Take the flight asked for since the last call: 1 and *flight, or 0. */
int Focal_ScrollPhysics_takeFlight(struct Focal_ScrollPhysics *view, struct Focal_Flight *flight);
/* What the table shows of the offset's record (null: no record), at a UI
 * step at `now_ms`: the offset follows it while it moves, and its rest ends
 * the motion. A move without a flight (a drag let go where it is) is
 * stamped `now_ms`. Returns nonzero while the offset is still changing. */
int Focal_ScrollPhysics_shown(struct Focal_ScrollPhysics *view,
                              const struct Focal_AnimationValue *value, double now_ms);
int Focal_ScrollPhysics_moving(const struct Focal_ScrollPhysics *view);
/* The indicator's frame for the offset. Its opacity is 1 while the offset
 * moves and 0 otherwise: the hold and fade are their own flight. */
struct Focal_ScrollIndicator Focal_ScrollPhysics_indicator(
    const struct Focal_ScrollPhysics *view, float viewport_length,
    float min_length, float inset);
/* The opacity's flight once the offset is at rest: from 1, held from the
 * last movement, then fading to 0. 0 while it moves or before it ever did. */
int Focal_ScrollPhysics_indicatorFlight(const struct Focal_ScrollPhysics *view,
                                        struct Focal_Flight *flight);
/* A finger touched the view. 0 when it was not coasting; 1 for a bounce,
 * which keeps returning to range; 2 for a fling within range, which stops
 * where it is, as on iOS: the owner stops the flight and reports where
 * (Focal_ScrollPhysics_caught). */
int Focal_ScrollPhysics_catch(const struct Focal_ScrollPhysics *view);
/* Whether a fling stopped at `velocity` was in its slow tail: the touch that
 * stopped it is the content's, not the view's. */
int Focal_ScrollPhysics_tail(float velocity);
/* The offset's flight was stopped at `value`: at rest there. */
void Focal_ScrollPhysics_caught(struct Focal_ScrollPhysics *view, float value);
/* Where the offset is headed: the spring target, else the current offset,
 * within range. */
float Focal_ScrollPhysics_restOffset(const struct Focal_ScrollPhysics *view);
/* Where a fling comes to rest, within range; otherwise the rest offset. */
float Focal_ScrollPhysics_projectedRestOffset(
    const struct Focal_ScrollPhysics *view);

#endif
