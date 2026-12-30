/* Transition motion; the contract is in include/focal_transition.h. */
#include "focal_transition.h"
#include "focal_ui.h"
#include "ui_internal.h"

#include <string.h>

/* A drag shows the newest report delivered at least this long before the
 * frame: the measured input-to-presentation delay lies in (1.282, 2.336] ms. */
#define PRESENTED_AGE_MS 2.0f

static void target(struct Focal_Transition *transition, int open, float velocity)
{
    transition->start = transition->offset;
    transition->target = open ? 0.0f : transition->closed;
    transition->target_open = (unsigned char)(open != 0);
    transition->elapsed_ms = 0;
    transition->velocity = velocity;
    transition->dragging = 0;
    transition->begin_ms = 0.0;
    transition->moving = transition->offset != transition->target;
    if (!transition->moving) transition->velocity = 0.0f;
    transition->flight = 1;
}

static int set_target(struct Focal_Transition *transition, int open,
                       float closed, unsigned int duration_ms,
                       float omega, enum Focal_TransitionTiming timing)
{
    float target_x = open ? 0.0f : closed;
    transition->closed = closed;
    transition->duration_ms = duration_ms ? duration_ms : 1;
    transition->omega = omega;
    transition->timing = (unsigned char)timing;
    transition->release_delay_ms = 0;
    if (!transition->initialized) {
        transition->offset = target_x;
        target(transition, open, 0.0f);
        transition->initialized = 1;
        transition->placed = 1;
        return 0;
    }
    if (!transition->dragging &&
        transition->target_open == (unsigned char)(open != 0) &&
        transition->target == target_x) return 0;
    target(transition, open, 0.0f);
    return 1;
}

int Focal_Transition_setTarget(struct Focal_Transition *transition, int open,
                                 float closed, unsigned int duration_ms)
{
    return set_target(transition, open, closed, duration_ms,
                       10000.0f/(float)(duration_ms ? duration_ms : 1u), FOCAL_TRANSITION_POPOVER);
}

int Focal_Transition_setBezierTarget(struct Focal_Transition *transition, int open,
                                      float closed, unsigned int duration_ms,
                                      float x1, float y1, float x2, float y2)
{
    int changed = set_target(transition, open, closed, duration_ms, 0.0f,
                             FOCAL_TRANSITION_CUBIC_BEZIER);
    transition->bezier_x1 = x1;
    transition->bezier_y1 = y1;
    transition->bezier_x2 = x2;
    transition->bezier_y2 = y2;
    return changed;
}

int Focal_Transition_setNavigationTarget(struct Focal_Transition *transition,
                                            int open, float closed)
{
    /* Captured native position animations: 500 ms, critical response with
     * omega = sqrt(1000/3). The coordinator's 350 ms is a different clock. */
    return set_target(transition, open, closed, 500u, 18.25741858f, FOCAL_TRANSITION_NAVIGATION);
}

void Focal_Transition_catch(struct Focal_Transition *transition, uint16_t owner,
                            unsigned int channel)
{
    if (transition->flying)
        (void)Focal_animationStop(owner, channel, &transition->offset, 0);
    transition->flight = transition->moving = 0;
    transition->drag_base = transition->offset;
}

/* The finger has the transition at `offset`. */
static void follow(struct Focal_Transition *transition, float offset,
                   float velocity, unsigned int input_counts, double delivery_ms)
{
    unsigned int previous_input = transition->drag_input;
    int first = !transition->dragging;
    float width = transition->closed;
    float closed_velocity = width != 0.0f ? velocity / width : 0.0f;
    if (transition->closed >= 0.0f) offset = offset > 0.0f ? offset : 0.0f;
    else offset = offset < 0.0f ? offset : 0.0f;
    if (!transition->dragging) {
        transition->drag_time = transition->drag_query_time = input_counts;
        transition->drag_samples = 1;
        transition->drag_velocity = closed_velocity;
        transition->drag_acceleration = 0.0f;
        transition->drag_average_velocity = closed_velocity;
        transition->drag_average_acceleration = 0.0f;
        for (unsigned int i = 0; i < 3; ++i) {
            transition->drag_velocities[i] = i ? 0.0f : closed_velocity;
            transition->drag_accelerations[i] = 0.0f;
        }
        transition->drag_changed = 0;
        Focal_Tracker_begin(&transition->presented);
    } else {
        float query_dt = (float)(input_counts-transition->drag_query_time) / 3000000.0f;
        transition->drag_query_time = input_counts;
        if (query_dt >= 0.01f || (query_dt > 0.001f && offset != transition->drag_offset)) {
            float dt = (float)(input_counts-transition->drag_time) / 3000000.0f;
            if (dt > 0.0f) {
                unsigned int count = transition->drag_samples;
                unsigned int index = count % 3u;
                float acceleration = (closed_velocity-transition->drag_velocity) / dt;
                float previous = transition->drag_acceleration;
                if (acceleration > previous+5.0f) acceleration = previous+5.0f;
                if (acceleration < previous-5.0f) acceleration = previous-5.0f;
                unsigned int divisor = count < 3u ? count+1u : 3u;
                float old_v = count < 3u ? 0.0f : transition->drag_velocities[index];
                float old_a = count < 3u ? 0.0f : transition->drag_accelerations[index];
                unsigned int prior = count < 3u ? count : 3u;
                transition->drag_average_velocity =
                    (transition->drag_average_velocity * prior-old_v+closed_velocity) / divisor;
                transition->drag_average_acceleration =
                    (transition->drag_average_acceleration * prior-old_a+acceleration) / divisor;
                transition->drag_velocities[index] = closed_velocity;
                transition->drag_accelerations[index] = acceleration;
                transition->drag_velocity = closed_velocity;
                transition->drag_acceleration = acceleration;
                transition->drag_time = input_counts;
                transition->drag_samples = count+1u;
                transition->drag_changed = 1;
            }
        }
    }
    /* Offsets only: the gesture's trackers estimate the finger's velocity. */
    if ((first || input_counts != previous_input) && delivery_ms > 0)
        Focal_Tracker_add(&transition->presented, offset, input_counts, delivery_ms, 0.0f, 0.0f);
    transition->drag_input = input_counts;
    transition->drag_offset = offset;
    transition->velocity = 0.0f;
    transition->moving = 0;
    transition->dragging = 1;
}

void Focal_Transition_drag(struct Focal_Transition *transition, float offset,
                             float velocity, unsigned int input_counts, double delivery_ms)
{
    follow(transition, transition->drag_base + offset, velocity, input_counts, delivery_ms);
}

void Focal_Transition_present(struct Focal_Transition *transition, double now_ms)
{
    if (!transition->dragging) return;
    /* Retain fractional display/input timestamps across the handoff. */
    (void)Focal_Tracker_presented(&transition->presented, now_ms, PRESENTED_AGE_MS,
                                  &transition->offset);
}

int Focal_Transition_due(const struct Focal_Transition *transition, double *at_ms)
{
    return transition->dragging &&
        Focal_Tracker_due(&transition->presented, PRESENTED_AGE_MS, at_ms);
}

void Focal_Transition_finishTracking(struct Focal_Transition *transition, double delivery_ms)
{
    /* Native handoff snapshots precede the post-sendEvent UP observation.
     * The traces bound that snapshot delay to (4.263, 11.258] ms; use 6 ms.
     * Tracking's publication delay is 2 ms, so sample it 4 ms earlier here.
     * Already published targets are never rolled back. */
    Focal_Transition_present(transition, delivery_ms-4.0);
}

int Focal_Transition_releaseDecision(struct Focal_Transition *transition,
                                       float velocity, unsigned int input_counts)
{
    unsigned char changed = transition->drag_changed;
    follow(transition, transition->drag_offset, velocity, input_counts, 0);
    transition->drag_changed = changed;
    float width = transition->closed < 0.0f ? -transition->closed : transition->closed;
    if (width == 0.0f) return 0;
    if (transition->drag_samples < 3u)
        return transition->drag_changed && transition->drag_average_velocity > 0.0f;
    float projected = transition->drag_offset / transition->closed +
        transition->drag_average_velocity * 0.35f +
        transition->drag_average_acceleration * (0.5f * 0.35f * 0.35f);
    float threshold = 187.5f * (288.0f / 163.0f) / width;
    if (threshold > 0.5f) threshold = 0.5f;
    return projected > threshold;
}

void Focal_Transition_release(struct Focal_Transition *transition, int open,
                               float velocity, double at_ms)
{
    float destination = open ? 0.0f : transition->closed;
    float distance = destination-transition->drag_offset;
    float speed = velocity > 0.0f ? velocity : -velocity;
    if (distance < 0.0f) distance = -distance;
    float duration_s = 0.35f;
    if (speed > 0.0f && distance/speed < duration_s) duration_s = distance/speed;
    if (duration_s < 0.001f) duration_s = 0.001f;
    target(transition, open, 0.0f);
    transition->omega = 9.233413f / duration_s;
    transition->duration_ms = duration_s * 1000.0f;
    transition->timing = FOCAL_TRANSITION_GESTURE_RELEASE;
    transition->release_delay_ms = 0.91f;
    transition->begin_ms = at_ms;
}

struct Focal_Flight Focal_Transition_flight(const struct Focal_Transition *transition, int fresh)
{
    struct Focal_Flight flight;
    const float closed = transition->closed;
    const float low = closed < 0.0f ? closed : 0.0f, high = closed < 0.0f ? 0.0f : closed;
    const int inside = transition->offset >= low && transition->offset <= high;
    memset(&flight, 0, sizeof flight);
    if (transition->timing == FOCAL_TRANSITION_CUBIC_BEZIER) {
        flight.curve = Focal_Curve_bezier(transition->duration_ms, transition->bezier_x1,
            transition->bezier_y1, transition->bezier_x2, transition->bezier_y2);
    } else {
        /* Open, close and gesture release share a critically damped spring
         * that stops the moment it crosses its target. A closing or
         * returning screen never passes 0, nor `closed` when it started
         * inside: its visible interval has hard ends. */
        flight.curve = Focal_Curve_spring(transition->omega, 1.0f);
        flight.curve.limits = FOCAL_CURVE_NO_OVERSHOOT | FOCAL_CURVE_CLAMP;
        flight.curve.minimum = closed < 0.0f && !inside ? -3.0e38f : low;
        flight.curve.maximum = closed >= 0.0f && !inside ? 3.0e38f : high;
        if (transition->timing == FOCAL_TRANSITION_POPOVER) {
            /* Popovers keep their themed clock and rest within half a pixel. */
            flight.curve.rest_distance = 0.5f;
            flight.curve.rest_velocity = 10.0f;
        } else {
            flight.curve.end_ms = transition->duration_ms;
        }
    }
    flight.target = transition->target;
    flight.value = transition->offset;
    flight.velocity = transition->velocity;
    flight.flags = FOCAL_FLIGHT_SET_VELOCITY | (fresh ? FOCAL_FLIGHT_SET_VALUE : 0);
    if (transition->followed) flight.flags |= FOCAL_FLIGHT_FOLLOWED;
    if (transition->begin_ms != 0.0) {
        flight.start_ms = transition->begin_ms;
        flight.delay_ms = transition->release_delay_ms;
    } else {
        flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    }
    return flight;
}

int Focal_Transition_step(struct Focal_Transition *transition, uint16_t owner,
                          unsigned int channel, double now_ms)
{
    struct Focal_AnimationValue value;
    if (transition->dragging) {
        /* A finger moves the layers itself; a flight it caught ends. */
        if (transition->flying) Focal_animationRemove(owner, channel);
        transition->flying = transition->flight = 0;
        Focal_Transition_present(transition, now_ms);
        return 1;
    }
    if (transition->flight) {
        transition->flight = 0;
        if (!transition->moving) {
            if (transition->flying) Focal_animationRemove(owner, channel);
            transition->flying = 0;
            return 0;
        }
        const struct Focal_Flight flight =
            Focal_Transition_flight(transition, !transition->flying || transition->placed);
        transition->placed = 0;
        transition->elapsed_ms = 0.0f;
        if (Focal_animate(owner, channel, &flight)) {
            /* No room: at the target at once. */
            transition->moving = 0;
        } else {
            transition->flying = 1;
        }
        /* The model holds where it ends; the draw shows the way there. */
        transition->offset = transition->target;
        transition->velocity = 0.0f;
        return 0;
    }
    if (!transition->flying || !Focal_animationValue(owner, channel, &value)) return 0;
    transition->elapsed_ms = value.elapsed_ms;
    if (value.phase == FOCAL_ANIMATION_REST) {
        transition->moving = 0;
        transition->flying = 0;
        Focal_animationRemove(owner, channel);
    }
    return 0;
}

int Focal_TransitionPan(struct Focal_Transition *transition,
                          const struct Focal_Gesture *gesture)
{
    /* Every report reaches the tracker with its own times, as the
     * presentation-time sampling needs. */
    const float origin = gesture->x - gesture->translation_x;
    const int canceled = gesture->phase == FOCAL_GESTURE_CANCELED;
    for (unsigned int i = 0; !canceled && i < gesture->sample_count; ++i) {
        const struct Focal_TouchSample *sample = &gesture->samples[i];
        /* A lift repeats the last position at the last movement's time. */
        unsigned int time = sample->phase == FOCAL_TOUCH_MOVED ? sample->time :
            gesture->moved_time;
        Focal_Transition_drag(transition, sample->x - origin, sample->velocity_x, time,
                               sample->time_ms);
    }
    if (gesture->phase != FOCAL_GESTURE_ENDED && !canceled)
        return FOCAL_TRANSITION_TRACKING;
    /* Released before any report moved it: nothing to release. */
    if (!transition->dragging) return FOCAL_TRANSITION_RETURNING;
    Focal_Transition_finishTracking(transition, gesture->time_ms);
    /* UIKit's transition keeps the last input velocity through a stationary
     * hold (navigation *_0.3_timed captures). A scroll recognizer's still-
     * release velocity is zero, but must not replace this kinetic history. */
    float velocity = transition->drag_velocity * transition->closed;
    int closing = gesture->phase == FOCAL_GESTURE_ENDED &&
        Focal_Transition_releaseDecision(transition, velocity, gesture->time);
    Focal_Transition_release(transition, !closing, canceled ? 0.0f : velocity, gesture->time_ms);
    return closing ? FOCAL_TRANSITION_CLOSING : FOCAL_TRANSITION_RETURNING;
}

int Focal_TransitionPan_receives(const struct Focal_Gesture *gesture)
{
    struct Focal_UI *ui = Focal_current();
    const struct Focal_GestureParams *params = ui->gestures.params;
    return gesture->kind == FOCAL_GESTURE_EDGE_PAN ||
        gesture->local_x >= (params ? params->edge_width : 0.0f);
}

int Focal_TransitionPan_begins(const struct Focal_Gesture *gesture)
{
    float x = gesture->translation_x, y = gesture->translation_y;
    return gesture->kind == FOCAL_GESTURE_EDGE_PAN ||
        (x < 0.0f ? -x : x) > (y < 0.0f ? -y : y) + 0.001f;
}

struct Focal_PushValues Focal_PushValues(const struct Focal_PushStyle *style,
                                             float progress, float closed_distance,
                                             float height)
{
    float p = progress < 0.0f ? 0.0f : progress > 1.0f ? 1.0f : progress;
    struct Focal_PushValues values;
    values.front_x = (1.0f - p) * closed_distance;
    values.underneath_x = -style->underneath_parallax * p;
    values.underneath_scale = 1.0f - (1.0f - style->underneath_scale) * p;
    values.underneath_y = style->underneath_drop * height * p;
    values.scrim = p * style->scrim_opacity;
    return values;
}

void Focal_pushApply(struct Focal_LayerTree *tree, const struct Focal_PushLayers *layers,
                       const struct Focal_PushValues *values)
{
    if (layers->underneath != FOCAL_LAYER_NONE) {
        const struct Focal_Layer *underneath = &tree->layers[layers->underneath];
        Focal_Layer_setScale(tree, layers->underneath,
            values->underneath_scale, values->underneath_scale,
            tree->layers[0].model.width * 0.5f - underneath->model.frame_x,
            tree->layers[0].model.height * 0.5f - underneath->model.frame_y);
        Focal_Layer_setPosition(tree, layers->underneath,
            values->underneath_x, values->underneath_y);
    }
    if (layers->front != FOCAL_LAYER_NONE)
        Focal_Layer_setPosition(tree, layers->front, values->front_x, 0.0f);
    if (layers->shadow != FOCAL_LAYER_NONE)
        Focal_Layer_setPosition(tree, layers->shadow, values->front_x, 0.0f);
    if (layers->scrim == FOCAL_LAYER_NONE) return;
    if (layers->scrim_dims) Focal_Layer_setDim(tree, layers->scrim, values->scrim);
    else Focal_Layer_setOpacity(tree, layers->scrim, values->scrim);
}

/* Each push value is linear in the offset o: with p = 1 - o / closed, the
 * front page and its shadow at o, the page underneath at -parallax * p and
 * drop * height * p, scaled by 1 - (1 - scale) * p, and the scrim's opacity,
 * or the dim that stands for it, at opacity * p. */
static void bind_one(uint16_t owner, unsigned int channel, const struct Focal_LayerTree *tree,
                     uint16_t layer, enum Focal_AnimatedProperty property, float at_open,
                     float per_offset, float a, float b)
{
    if (layer == FOCAL_LAYER_NONE) return;
    (void)Focal_animationBind(owner, channel, tree->layers[layer].model.id, property,
                              at_open, per_offset, a < b ? a : b, a < b ? b : a);
}

void Focal_pushBind(uint16_t owner, unsigned int channel, const struct Focal_LayerTree *tree,
                    const struct Focal_PushLayers *layers, const struct Focal_PushStyle *style,
                    float closed_distance, float height)
{
    Focal_animationUnbind(owner, channel);
    if (closed_distance == 0.0f) return;
    const float k = 1.0f / closed_distance;
    const float parallax = style->underneath_parallax, drop = style->underneath_drop * height;
    const float shrink = 1.0f - style->underneath_scale;
    bind_one(owner, channel, tree, layers->front, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f,
             0.0f, closed_distance);
    bind_one(owner, channel, tree, layers->shadow, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f,
             0.0f, closed_distance);
    bind_one(owner, channel, tree, layers->underneath, FOCAL_ANIMATE_POSITION_X, -parallax,
             parallax * k, -parallax, 0.0f);
    bind_one(owner, channel, tree, layers->underneath, FOCAL_ANIMATE_POSITION_Y, drop,
             -drop * k, 0.0f, drop);
    bind_one(owner, channel, tree, layers->underneath, FOCAL_ANIMATE_SCALE_X,
             1.0f - shrink, shrink * k, 1.0f - shrink, 1.0f);
    bind_one(owner, channel, tree, layers->underneath, FOCAL_ANIMATE_SCALE_Y,
             1.0f - shrink, shrink * k, 1.0f - shrink, 1.0f);
    bind_one(owner, channel, tree, layers->scrim,
             layers->scrim_dims ? FOCAL_ANIMATE_DIM : FOCAL_ANIMATE_OPACITY, style->scrim_opacity,
             -style->scrim_opacity * k, 0.0f, style->scrim_opacity);
}

void Focal_pushObserve(struct Focal_PushState *out,
                         const struct Focal_LayerTree *tree,
                         const struct Focal_PushLayers *layers, unsigned int kind,
                         int moving, float progress,
                         const struct Focal_PushValues *values)
{
    ++out->sequence;
    __sync_synchronize();
    out->kind = kind;
    out->moving = moving != 0;
    out->progress = progress;
    out->values = *values;
    if (layers->underneath != FOCAL_LAYER_NONE) {
        const struct Focal_Layer *underneath = &tree->layers[layers->underneath];
        out->values.underneath_x = underneath->model.position_x;
        out->values.underneath_y = underneath->model.position_y;
        out->values.underneath_scale = underneath->model.scale_x;
    }
    if (layers->front != FOCAL_LAYER_NONE)
        out->values.front_x = tree->layers[layers->front].model.position_x;
    if (layers->scrim != FOCAL_LAYER_NONE)
        out->values.scrim = layers->scrim_dims ?
            (float)tree->layers[layers->scrim].model.dim / 255.0f :
            tree->layers[layers->scrim].model.opacity;
    __sync_synchronize();
    ++out->sequence;
}

const struct Focal_PushState *Focal_PushState_at(uint32_t id)
{
    const struct Focal_PushState *state = Focal__Navigation_pushStateAt(id);
    return state ? state : Focal__Presentation_pushStateAt(id);
}
