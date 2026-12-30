/* Scroll policy; the contract is in include/focal_scroll_physics.h, and the
 * flights each motion takes are ../MOTION.md's scroll row. */
#include "focal_scroll_physics.h"
#include "focal_tracker.h"
#include "focal_motion_math.h"

#define PIXELS_PER_POINT (288.0f / 163.0f)
#define BOUNCE_SPRING_OMEGA 10.909579f
#define FLING_DECAY_RATE 2.002f
/* UIKit adds its decayed velocity once per 1 ms: the closed form matches
 * that sum's travel, and its stop to within half a millisecond, from half a
 * millisecond into the decay, exp(-2.002 * 0.0005) (the long_fling traces;
 * MOTION.md, "Continuous against today's discrete sums"). */
#define FLING_SUM_VELOCITY 0.998999f
/* B cap: 3000 native points/s, converted to camera pixels/s. */
#define BOUNDARY_LINEAR_LIMIT (3000.0f * PIXELS_PER_POINT)
#define SCRUB_RELEASE_VELOCITY_RATIO 0.654063f
#define RUBBER_BAND 0.55f
#define TOUCH_THRESHOLD_PX (10.0f * PIXELS_PER_POINT)
#define FLING_STOP_VELOCITY (10.0f * PIXELS_PER_POINT)
/* A fling's tail: under two pixels a frame, a second or so before it stops. The
 * row under a finger is plain to see, so a touch there is meant for the row. */
#define FLING_TAIL_VELOCITY (60.0f * PIXELS_PER_POINT)
#define INDICATOR_MIN_LENGTH (36.0f * PIXELS_PER_POINT)
#define INDICATOR_OVERSCROLL_FLOOR (7.0f * PIXELS_PER_POINT)
#define REST_DISTANCE 0.82f
#define REST_VELOCITY 50.0f
/* A release keeps its first frames where the finger left it. */
#define RELEASE_HOLD_FRAMES 2u
#define MAX_STEP_MS 100.0f
/* The frame after a request already shows one frame of motion. */
#define FIRST_FRAME_MS 17u
#define SCROLL_GLIDE_MS 200.0f
#define INDICATOR_HOLD_MS 1000u
#define INDICATOR_FRAME_MS 17u
#define INDICATOR_FADE_MS 250.0f

static float clamp_offset(const struct Focal_ScrollPhysics *view, float offset)
{
    if (offset < 0.0f) return 0.0f;
    if (offset > view->max_offset) return view->max_offset;
    return offset;
}

/* Diminishing travel past an end, approaching the viewport length. */
static float band(const struct Focal_ScrollPhysics *view, float distance)
{
    return Focal_rubberBand(distance, view->viewport > 1.0f ? view->viewport : 1.0f, RUBBER_BAND);
}

static struct Focal_Curve bounce_curve(void)
{
    struct Focal_Curve curve = Focal_Curve_spring(BOUNCE_SPRING_OMEGA, 1.0f);
    curve.rest_distance = REST_DISTANCE;
    curve.rest_velocity = REST_VELOCITY;
    return curve;
}

static struct Focal_Curve fling_curve(const struct Focal_ScrollPhysics *view)
{
    /* The sum stops on the first whole millisecond below the stop
     * velocity, a millisecond after this form would: a millisecond's decay
     * lower. */
    struct Focal_Curve curve = Focal_Curve_decay(FLING_DECAY_RATE, FLING_STOP_VELOCITY * 0.998f);
    curve.limits = FOCAL_CURVE_CLAMP;
    curve.minimum = 0.0f;
    curve.maximum = view->max_offset;
    return curve;
}

/* Ask for `curve` toward `target`, from the offset and velocity the physics
 * holds (`from_here`) or from wherever the draw has the motion under way. */
static void request(struct Focal_ScrollPhysics *view, const struct Focal_Curve *curve,
                    float target, int from_here)
{
    struct Focal_Flight *flight = &view->flight;
    /* A flight not handed over yet would have started from here. */
    if (view->requested && (flight->flags & FOCAL_FLIGHT_SET_VALUE)) from_here = 1;
    *flight = (struct Focal_Flight){0};
    flight->curve = *curve;
    flight->target = target;
    if (from_here) {
        flight->value = view->offset;
        flight->velocity = view->velocity;
        flight->flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_SET_VELOCITY;
    }
    flight->step_cap_ms = MAX_STEP_MS;
    flight->flags |= FOCAL_FLIGHT_FOLLOWED;
    view->target = target;
    view->requested = 1;
}

/* From the first drawn frame after the request, which already shows one
 * frame of motion. */
static void at_presentation(struct Focal_ScrollPhysics *view)
{
    view->flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    view->flight.delay_ms = -(float)FIRST_FRAME_MS;
}

/* A release holds its first frames, then moves a whole frame at a time. */
static void held(struct Focal_ScrollPhysics *view)
{
    view->flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    view->flight.delay_ms = 0.0f;
    view->flight.hold_frames = RELEASE_HOLD_FRAMES;
}

static void begin_motion(struct Focal_ScrollPhysics *view, unsigned char phase)
{
    view->phase = phase;
    view->indicator_hold_extra_ms = 0;
    view->motion_lead_ms = 0;
}

void Focal_ScrollPhysics_reset(struct Focal_ScrollPhysics *view, float offset,
                             float viewport, float content)
{
    view->viewport = viewport > 0.0f ? viewport : 0.0f;
    view->max_offset = content > view->viewport ? content - view->viewport : 0.0f;
    view->offset = view->target = clamp_offset(view, offset);
    view->velocity = 0.0f;
    view->drag_origin = view->drag_translation = 0.0f;
    view->scrub_origin = view->offset;
    view->last_motion_ms = 0;
    view->phase = FOCAL_SCROLL_REST;
    view->requested = 0;
    view->motion_time_pending = 0;
    view->indicator_hold_extra_ms = 0;
    view->motion_lead_ms = 0;
}

/* The bounce back to `boundary` from `offset`. The critical response is
 * (A + B*t)*exp(-omega*t). Limit B, not the derivative: an existing
 * displacement contributes omega*A to B. This entry rule has no knowledge of
 * the input source or which end was hit. */
static void enter_boundary(struct Focal_ScrollPhysics *view, float boundary,
                           float offset, float linear)
{
    const struct Focal_Curve curve = bounce_curve();
    float displacement = offset - boundary;
    if (linear < -BOUNDARY_LINEAR_LIMIT) linear = -BOUNDARY_LINEAR_LIMIT;
    else if (linear > BOUNDARY_LINEAR_LIMIT) linear = BOUNDARY_LINEAR_LIMIT;
    view->offset = offset;
    view->velocity = linear - BOUNCE_SPRING_OMEGA * displacement;
    begin_motion(view, FOCAL_SCROLL_SPRING);
    request(view, &curve, boundary, 1);
}

/* The flight under way goes on from where it is shown, as `view->flight` now
 * says. One not handed over yet still starts where it would have. */
static void carry_on(struct Focal_ScrollPhysics *view)
{
    if (!view->requested) {
        view->flight.flags &=
            (uint8_t)~(FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_SET_VELOCITY);
        view->flight.hold_frames = 0;
        at_presentation(view);
    }
    view->requested = 1;
}

void Focal_ScrollPhysics_resize(struct Focal_ScrollPhysics *view, float viewport,
                              float content)
{
    float max_offset;
    const float fling_rest = Focal_ScrollPhysics_projectedRestOffset(view);
    const int flinging = view->phase == FOCAL_SCROLL_FLING &&
        view->offset == clamp_offset(view, view->offset);
    view->viewport = viewport > 0.0f ? viewport : 0.0f;
    max_offset = content > view->viewport ? content - view->viewport : 0.0f;
    if (max_offset == view->max_offset) return;
    view->max_offset = max_offset;
    if (view->phase == FOCAL_SCROLL_DRAG) return;
    if (view->phase == FOCAL_SCROLL_SCRUB) {
        float previous = view->offset;
        view->offset = clamp_offset(view, view->offset);
        view->scrub_origin = clamp_offset(view, view->scrub_origin);
        view->target = view->offset;
        view->velocity = 0.0f;
        if (view->offset != previous) view->motion_time_pending = 1;
        return;
    }
    if (view->phase == FOCAL_SCROLL_SPRING || view->phase == FOCAL_SCROLL_FOCUS) {
        const float target = clamp_offset(view, view->target);
        if (target != view->target) {
            /* The motion under way turns toward the new end. */
            view->flight.target = view->target = target;
            carry_on(view);
        }
    }
    if (flinging && view->offset == clamp_offset(view, view->offset)) {
        const float rest = Focal_ScrollPhysics_projectedRestOffset(view);
        if (rest != fling_rest) {
            /* The end it was to reach or stop short of moved: it flies on to
             * where the new one lets it. */
            view->flight.curve = fling_curve(view);
            view->flight.then_target = max_offset;
            view->target = rest;
            carry_on(view);
        }
    }
    if (view->offset != clamp_offset(view, view->offset) &&
        view->phase != FOCAL_SCROLL_SPRING) {
        const struct Focal_Curve curve = bounce_curve();
        const int moving = Focal_ScrollPhysics_moving(view);
        begin_motion(view, FOCAL_SCROLL_SPRING);
        request(view, &curve, clamp_offset(view, view->offset), !moving);
        at_presentation(view);
        if (moving) view->flight.delay_ms = 0.0f;
    }
}

void Focal_ScrollPhysics_scrollTo(struct Focal_ScrollPhysics *view, float offset,
                                 double now_ms)
{
    /* A 200 ms cubic ease-out on the wall clock: a frame that cannot keep up
     * skips intermediate positions instead of stretching the motion, and one
     * arriving after the nominal end draws the final position. */
    const struct Focal_Curve glide = Focal_Curve_timed(SCROLL_GLIDE_MS, FOCAL_EASE_OUT_CUBIC);
    const float target = clamp_offset(view, offset);
    float farthest;
    int from_here;
    if (view->phase == FOCAL_SCROLL_DRAG || view->phase == FOCAL_SCROLL_SCRUB)
        return;
    if (view->phase == FOCAL_SCROLL_REST && view->offset == target) return;
    if (view->phase == FOCAL_SCROLL_FOCUS && view->target == target) return;
    from_here = !Focal_ScrollPhysics_moving(view);
    /* Farther than a viewport, only the last viewport of the way is shown:
     * the motion looks the same however far the rows are, and no row between
     * is laid out to pass by. One under way may fall a viewport more behind
     * before it skips ahead, so quick steps join up. */
    farthest = view->viewport * (from_here ? 1.0f : 2.0f);
    if (target - view->offset > farthest) {
        view->offset = target - farthest;
        from_here = 1;
    } else if (view->offset - target > farthest) {
        view->offset = target + farthest;
        from_here = 1;
    }
    if (from_here) view->velocity = 0.0f;
    request(view, &glide, target, from_here);
    view->flight.step_cap_ms = 0.0f;
    view->flight.start_ms = now_ms;
    begin_motion(view, FOCAL_SCROLL_FOCUS);
}

void Focal_ScrollPhysics_reveal(struct Focal_ScrollPhysics *view, float start,
                              float end, double now_ms)
{
    /* Reveal against where the view is headed, so repeated steps during a
     * spring each move one more row rather than restarting from the
     * current frame. */
    float base = Focal_ScrollPhysics_restOffset(view);
    float target = base;
    if (end - start >= view->viewport || start < base) target = start;
    else if (end > base + view->viewport) target = end - view->viewport;
    Focal_ScrollPhysics_scrollTo(view, target, now_ms);
}

static void drag_by(struct Focal_ScrollPhysics *view, float translation, float threshold)
{
    float raw, previous = view->offset, delta;
    if (view->phase != FOCAL_SCROLL_DRAG) {
        /* Catching a moving list stops it where it is. */
        view->drag_origin = view->offset;
        view->drag_translation = translation;
        view->velocity = 0.0f;
        view->requested = 0;
        begin_motion(view, FOCAL_SCROLL_DRAG);
    }
    delta = translation - view->drag_translation;
    if (delta > threshold) delta -= threshold;
    else if (delta < -threshold) delta += threshold;
    else delta = 0.0f;
    raw = view->drag_origin - delta;
    /* A drag that starts inside an overshoot continues from its unbanded
     * position. */
    if (raw < 0.0f) view->offset = -band(view, -raw);
    else if (raw > view->max_offset)
        view->offset = view->max_offset + band(view, raw - view->max_offset);
    else view->offset = raw;
    if (view->offset != previous) view->motion_time_pending = 1;
}

void Focal_ScrollPhysics_drag(struct Focal_ScrollPhysics *view, float translation)
{
    drag_by(view, translation, TOUCH_THRESHOLD_PX);
}

void Focal_ScrollPhysics_follow(struct Focal_ScrollPhysics *view, float translation)
{
    drag_by(view, translation, 0.0f);
}

void Focal_ScrollPhysics_scrubBegin(struct Focal_ScrollPhysics *view)
{
    view->scrub_origin = clamp_offset(view, view->offset);
    view->offset = view->target = view->scrub_origin;
    view->velocity = 0.0f;
    view->requested = 0;
    begin_motion(view, FOCAL_SCROLL_SCRUB);
    view->motion_time_pending = 1;
}

void Focal_ScrollPhysics_scrub(struct Focal_ScrollPhysics *view,
                             float track_translation, float track_length,
                             float knob_length)
{
    float content_length, translation, offset, previous;
    if (view->phase != FOCAL_SCROLL_SCRUB) return;
    (void)knob_length;
    if (track_length <= 0.0f || view->max_offset <= 0.0f) return;
    translation = track_translation;
    if (translation > TOUCH_THRESHOLD_PX)
        translation -= TOUCH_THRESHOLD_PX;
    else if (translation < -TOUCH_THRESHOLD_PX)
        translation += TOUCH_THRESHOLD_PX;
    else translation = 0.0f;
    content_length = view->viewport + view->max_offset;
    offset = view->scrub_origin + translation * content_length / track_length;
    previous = view->offset;
    if (offset < 0.0f)
        view->offset = -band(view, -offset);
    else if (offset > view->max_offset)
        view->offset = view->max_offset + band(view, offset - view->max_offset);
    else
        view->offset = offset;
    view->target = clamp_offset(view, view->offset);
    view->velocity = 0.0f;
    if (view->offset != previous) view->motion_time_pending = 1;
}

static void release(struct Focal_ScrollPhysics *view, float velocity);

void Focal_ScrollPhysics_scrubEnd(struct Focal_ScrollPhysics *view,
                                 float velocity, float track_length)
{
    float content_length, content_velocity;
    if (view->phase != FOCAL_SCROLL_SCRUB) return;
    content_length = view->viewport + view->max_offset;
    content_velocity = track_length > 0.0f ?
        SCRUB_RELEASE_VELOCITY_RATIO * velocity * content_length / track_length :
        0.0f;
    /* Reuse drag release's fling threshold, decay, and edge bounce. The
     * regular release API takes finger velocity opposite content direction. */
    view->phase = FOCAL_SCROLL_DRAG;
    release(view, -content_velocity);
    view->indicator_hold_extra_ms = 0u;
}

static void release(struct Focal_ScrollPhysics *view, float velocity)
{
    float bounded;
    if (view->phase != FOCAL_SCROLL_DRAG) return;
    view->motion_time_pending = 1;
    view->indicator_hold_extra_ms = 0;
    bounded = clamp_offset(view, view->offset);
    if (bounded != view->offset) {
        float displacement = view->offset - bounded;
        float distance_pt = displacement < 0.0f ?
            -displacement / PIXELS_PER_POINT : displacement / PIXELS_PER_POINT;
        float outward_basis_pt;
        float outward_basis;
        /* Fitted B coefficients vary by edge for 26, 82 and 149 point pulls. */
        if (displacement < 0.0f) {
            if (distance_pt <= 26.0f)
                outward_basis_pt = 289.0f - (26.0f - distance_pt) * 11.0f / 56.0f;
            else if (distance_pt <= 82.0f)
                outward_basis_pt = 289.0f - (distance_pt - 26.0f) * 11.0f / 56.0f;
            else if (distance_pt <= 149.0f)
                outward_basis_pt = 278.0f + (distance_pt - 82.0f) * 45.0f / 67.0f;
            else outward_basis_pt = 323.0f;
        } else {
            if (distance_pt <= 26.0f)
                outward_basis_pt = 300.0f - (26.0f - distance_pt) * 6.5f / 56.0f;
            else if (distance_pt <= 82.0f)
                outward_basis_pt = 300.0f - (distance_pt - 26.0f) * 6.5f / 56.0f;
            else if (distance_pt <= 149.0f)
                outward_basis_pt = 293.5f + (distance_pt - 82.0f) * 19.5f / 67.0f;
            else outward_basis_pt = 313.0f;
        }
        outward_basis = (displacement < 0.0f ? -outward_basis_pt :
                         outward_basis_pt) * PIXELS_PER_POINT;
        {
            float outward = displacement < 0.0f ? velocity : -velocity;
            if (outward > outward_basis_pt * PIXELS_PER_POINT)
                outward_basis = displacement < 0.0f ? -outward : outward;
            enter_boundary(view, bounded, view->offset, outward_basis);
        }
        held(view);
        /* A short pull past the bottom ends a frame early. */
        if (displacement > 0.0f && distance_pt <= 30.0f)
            view->motion_lead_ms = INDICATOR_FRAME_MS;
    } else {
        view->velocity = -velocity;
        if (view->velocity > FLING_STOP_VELOCITY ||
            view->velocity < -FLING_STOP_VELOCITY) {
            const struct Focal_Curve fling = fling_curve(view);
            begin_motion(view, FOCAL_SCROLL_FLING);
            request(view, &fling, 0.0f, 1);
            view->flight.velocity *= FLING_SUM_VELOCITY;
            held(view);
            /* A fling that reaches an end bounces there, within the bounce's
             * entry limit, for the rest of that frame. */
            view->flight.flags |= FOCAL_FLIGHT_THEN;
            view->flight.then = bounce_curve();
            view->flight.then_target = view->velocity < 0.0f ? 0.0f : view->max_offset;
            view->flight.then_velocity_limit = BOUNDARY_LINEAR_LIMIT;
            view->target = Focal_ScrollPhysics_projectedRestOffset(view);
            view->indicator_hold_extra_ms = INDICATOR_FRAME_MS;
            view->motion_lead_ms = INDICATOR_FRAME_MS;
        } else {
            view->velocity = 0.0f;
            view->target = view->offset;
            view->phase = FOCAL_SCROLL_REST;
            view->indicator_hold_extra_ms = INDICATOR_FRAME_MS;
        }
    }
}

void Focal_ScrollPhysics_release(struct Focal_ScrollPhysics *view, float velocity)
{
    /* A finger released outside the bounds returns to that edge with the
     * held-pull response. Momentum starts only within bounds. Indicator
     * scrubbing has its own measured release response and calls release(). */
    if (view->offset != clamp_offset(view, view->offset)) velocity = 0.0f;
    release(view, velocity);
}

int Focal_ScrollPhysics_takeFlight(struct Focal_ScrollPhysics *view, struct Focal_Flight *flight)
{
    if (!view->requested) return 0;
    *flight = view->flight;
    view->requested = 0;
    return 1;
}

int Focal_ScrollPhysics_shown(struct Focal_ScrollPhysics *view,
                              const struct Focal_AnimationValue *value, double now_ms)
{
    if (Focal_ScrollPhysics_moving(view)) {
        /* A flight asked for and not handed over yet starts from here. */
        if (view->requested || !value) return 1;
        if (value->phase != FOCAL_ANIMATION_REST) {
            if (value->phase == FOCAL_ANIMATION_MOVING) {
                view->offset = value->value;
                view->velocity = value->velocity;
                view->seen_ms = value->seen_ms;
            }
            return 1;
        }
        view->offset = value->value;
        view->velocity = 0.0f;
        /* A fling that ended at an end bounced there: its indicator holds
         * as a bounce's does. */
        if (view->phase == FOCAL_SCROLL_FLING &&
            (view->offset <= 0.0f || view->offset >= view->max_offset))
            view->indicator_hold_extra_ms = 0;
        view->target = clamp_offset(view, view->offset);
        view->phase = FOCAL_SCROLL_REST;
        view->last_motion_ms = value->rest_ms > view->motion_lead_ms ?
            value->rest_ms - view->motion_lead_ms : 0.0;
        view->motion_lead_ms = 0;
        view->motion_time_pending = 0;
        return 0;
    }
    if (view->phase != FOCAL_SCROLL_DRAG && view->phase != FOCAL_SCROLL_SCRUB &&
        view->motion_time_pending) {
        view->last_motion_ms = now_ms;
        view->motion_time_pending = 0;
    }
    return 0;
}

int Focal_ScrollPhysics_moving(const struct Focal_ScrollPhysics *view)
{
    return view->phase == FOCAL_SCROLL_SPRING ||
        view->phase == FOCAL_SCROLL_FLING || view->phase == FOCAL_SCROLL_FOCUS;
}

float Focal_ScrollPhysics_restOffset(const struct Focal_ScrollPhysics *view)
{
    return clamp_offset(view, (view->phase == FOCAL_SCROLL_SPRING ||
                        view->phase == FOCAL_SCROLL_FOCUS) ?
                        view->target : view->offset);
}

float Focal_ScrollPhysics_projectedRestOffset(
    const struct Focal_ScrollPhysics *view)
{
    struct Focal_CurveState state = {0};
    struct Focal_Curve fling;
    if (view->phase != FOCAL_SCROLL_FLING)
        return Focal_ScrollPhysics_restOffset(view);
    fling = fling_curve(view);
    state.value = view->offset;
    state.velocity = view->velocity;
    /* A fling not handed over yet starts as its flight will. */
    if (view->requested && (view->flight.flags & FOCAL_FLIGHT_SET_VELOCITY))
        state.velocity = view->flight.velocity;
    return clamp_offset(view, Focal_Curve_restValue(&fling, &state, 0.0f));
}

void Focal_ScrollPhysics_revealWithInertia(struct Focal_ScrollPhysics *view,
                                           float start, float end,
                                           float margin_px, double now_ms)
{
    float offset_at_key = 0.0f, projected_rest = 0.0f;
    int carry_fling = 0;

    if (view->phase == FOCAL_SCROLL_DRAG ||
        view->phase == FOCAL_SCROLL_SCRUB) return;
    if (margin_px < 0.0f) margin_px = 0.0f;

    if (view->phase == FOCAL_SCROLL_FLING &&
        clamp_offset(view, view->offset) == view->offset) {
        projected_rest = Focal_ScrollPhysics_projectedRestOffset(view);
        offset_at_key = view->offset;
        /* The fling carries on from where the draw has it at the key, a
         * frame or so on from where the UI side last read it. */
        if (!view->requested && now_ms > view->seen_ms && view->seen_ms > 0.0)
            offset_at_key = projected_rest - (projected_rest - view->offset) *
                Focal_expNegative(-FLING_DECAY_RATE * (float)(now_ms - view->seen_ms) * 0.001f);
        carry_fling = 1;
    }

    /* Animate from the presented offset, including offscreen returns. */
    start -= margin_px;
    end += margin_px;
    {
        float base = Focal_ScrollPhysics_restOffset(view);
        float target = base;
        if (start < base) target = start;
        else if (end > base + view->viewport)
            target = end - view->viewport;
        Focal_ScrollPhysics_scrollTo(view, target, now_ms);

        if (carry_fling) {
            target = clamp_offset(view, view->target + projected_rest -
                                  offset_at_key);
            if (view->phase == FOCAL_SCROLL_FOCUS)
                view->flight.target = view->target = target;
            else
                Focal_ScrollPhysics_scrollTo(view, target, now_ms);
        }
    }
}

struct Focal_ScrollIndicator Focal_ScrollPhysics_indicator(
    const struct Focal_ScrollPhysics *view, float viewport_length,
    float min_length, float inset)
{
    struct Focal_ScrollIndicator indicator;
    float viewport = viewport_length > 0.0f ? viewport_length : 0.0f;
    float safe_inset = inset > 0.0f ? inset : 0.0f;
    float track = viewport - 2.0f * safe_inset;
    float minimum = min_length > 0.0f ? min_length : 0.0f;
    float content_length = view->viewport + view->max_offset;
    float length;
    float overshoot;

    if (track < 0.0f) track = 0.0f;
    if (minimum < INDICATOR_MIN_LENGTH) minimum = INDICATOR_MIN_LENGTH;
    length = content_length > 0.0f ?
        track * view->viewport / content_length : track;
    if (length < minimum) length = minimum;
    length = (float)(unsigned int)(length + 0.5f);
    if (view->offset < 0.0f) {
        overshoot = -view->offset;
        length -= overshoot;
        if (length < INDICATOR_OVERSCROLL_FLOOR)
            length = INDICATOR_OVERSCROLL_FLOOR;
        indicator.position = safe_inset;
    } else if (view->offset > view->max_offset) {
        overshoot = view->offset - view->max_offset;
        length -= overshoot;
        if (length < INDICATOR_OVERSCROLL_FLOOR)
            length = INDICATOR_OVERSCROLL_FLOOR;
        indicator.position = viewport - safe_inset - length;
    } else if (view->max_offset > 0.0f) {
        indicator.position = safe_inset + (track - length) *
            view->offset / view->max_offset;
        indicator.position = (float)(unsigned int)(indicator.position + 0.5f);
    } else {
        indicator.position = safe_inset;
    }
    indicator.length = length;
    indicator.opacity = view->max_offset > 0.0f &&
        (Focal_ScrollPhysics_moving(view) || view->motion_time_pending) ? 1.0f : 0.0f;
    return indicator;
}

int Focal_ScrollPhysics_indicatorFlight(const struct Focal_ScrollPhysics *view,
                                        struct Focal_Flight *flight)
{
    if (view->max_offset <= 0.0f || Focal_ScrollPhysics_moving(view) ||
        view->motion_time_pending || view->last_motion_ms == 0.0) return 0;
    *flight = (struct Focal_Flight){0};
    /* The fade's x and y control points are iOS's ease-in-out. */
    flight->curve = Focal_Curve_bezier(INDICATOR_FADE_MS, 0.42f, 0.0f, 0.58f, 1.0f);
    flight->target = 0.0f;
    flight->value = 1.0f;
    flight->flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_SET_VELOCITY;
    flight->start_ms = view->last_motion_ms;
    flight->delay_ms = (float)(INDICATOR_HOLD_MS + view->indicator_hold_extra_ms);
    return 1;
}

int Focal_ScrollPhysics_catch(const struct Focal_ScrollPhysics *view)
{
    if (view->phase != FOCAL_SCROLL_FLING && view->phase != FOCAL_SCROLL_SPRING) return 0;
    return view->phase == FOCAL_SCROLL_FLING &&
        clamp_offset(view, view->offset) == view->offset ? 2 : 1;
}

int Focal_ScrollPhysics_tail(float velocity)
{
    return velocity < FLING_TAIL_VELOCITY && velocity > -FLING_TAIL_VELOCITY;
}

void Focal_ScrollPhysics_caught(struct Focal_ScrollPhysics *view, float value)
{
    view->offset = view->target = value;
    view->velocity = 0.0f;
    view->requested = 0;
    view->phase = FOCAL_SCROLL_REST;
    view->motion_lead_ms = 0;
    view->motion_time_pending = 1;
}
