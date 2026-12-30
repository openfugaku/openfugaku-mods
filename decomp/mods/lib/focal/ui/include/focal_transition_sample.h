#ifndef FOCAL_TRANSITION_SAMPLE_H
#define FOCAL_TRANSITION_SAMPLE_H

/* A transition's flight run alone, the way the animation table steps a
 * record, for previews and checks that sample its curve without the
 * runtime. Time zero is the first advance; the flight's delay holds the
 * value there. The transition's offset is what the draw would show. */

#include "focal_transition.h"

struct Focal_TransitionSample {
    struct Focal_Flight flight;
    struct Focal_CurveState state;
    float delay_ms; /* left before the curve runs */
};

/* Begin the flight to the transition's latest target: a first one
 * (`fresh`) from the transition's offset, a later one from where the sample
 * is, as Focal_Transition_flight says. */
static inline void Focal_TransitionSample_begin(struct Focal_TransitionSample *sample,
                                                struct Focal_Transition *transition, int fresh)
{
    struct Focal_CurveState state = {0};
    if (!fresh) state.value = sample->state.value, state.velocity = sample->state.velocity;
    sample->flight = Focal_Transition_flight(transition, fresh);
    if (sample->flight.flags & FOCAL_FLIGHT_SET_VALUE) state.value = sample->flight.value;
    if (sample->flight.flags & FOCAL_FLIGHT_SET_VELOCITY)
        state.velocity = sample->flight.velocity;
    if (sample->flight.curve.kind == FOCAL_CURVE_TIMED) state.velocity = 0.0f;
    state.from = state.value;
    sample->state = state;
    sample->delay_ms = sample->flight.delay_ms;
    transition->flight = 0;
    transition->offset = state.value;
    transition->elapsed_ms = 0.0f;
}

/* Advance by `dt_ms`; return whether it still moves. */
static inline int Focal_TransitionSample_advance(struct Focal_TransitionSample *sample,
                                                 struct Focal_Transition *transition,
                                                 float dt_ms)
{
    if (!transition->moving) return 0;
    if (sample->delay_ms > 0.0f) {
        const float waited = dt_ms < sample->delay_ms ? dt_ms : sample->delay_ms;
        sample->delay_ms -= waited;
        dt_ms -= waited;
        if (dt_ms <= 0.0f) return 1;
    } else if (sample->delay_ms < 0.0f) {
        dt_ms -= sample->delay_ms;
        sample->delay_ms = 0.0f;
    }
    transition->moving = (unsigned char)Focal_Curve_step(
        &sample->flight.curve, &sample->state, sample->flight.target, dt_ms, 0);
    transition->offset = sample->state.value;
    transition->velocity = sample->state.velocity;
    transition->elapsed_ms = sample->state.elapsed_ms;
    return transition->moving;
}

#endif
