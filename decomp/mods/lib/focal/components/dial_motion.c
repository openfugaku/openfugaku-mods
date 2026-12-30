/* Dial and choice strip policy; the contract is in dial_motion.h, and the
 * flights are ../MOTION.md's dial row. */
#include "dial_motion.h"

/* The prototype's constants: a coast loses 6% of its speed every 16 ms,
 * -ln(0.94) / 16 ms; a release slower than 300 px/s settles at once and a
 * coast slower than 80 px/s ends; the held step moves 0.7 of a step past
 * it. */
#define COAST_DECAY_RATE 3.867f
#define COAST_START_PX_PER_S 300.0f
#define COAST_STOP_PX_PER_S 80.0f
#define HOLD_REACH 0.7f
#define SETTLE_MS 200.0f

static float magnitude(float value)
{
    return value < 0.0f ? -value : value;
}

static int rounded(float value)
{
    return (int)(value + (value < 0.0f ? -0.5f : 0.5f));
}

static void hold(struct Focal__DialMotion *motion)
{
    const float away = motion->position - (float)motion->held;
    if (away > HOLD_REACH || away < -HOLD_REACH)
        motion->held = (int16_t)rounded(motion->position);
}

unsigned int Focal__DialMotion_step(const struct Focal__DialMotion *motion)
{
    const int last = motion->count ? (int)motion->count - 1 : 0;
    return (unsigned int)(motion->held < 0 ? 0 : motion->held > last ? last : motion->held);
}

void Focal__DialMotion_rest(struct Focal__DialMotion *motion, unsigned int step,
                            unsigned int count)
{
    motion->count = (uint16_t)count;
    motion->held = (int16_t)step;
    motion->position = motion->target = (float)step;
    motion->velocity = 0.0f;
    motion->phase = FOCAL_DIAL_IDLE;
    motion->gliding = 0;
    motion->requested = 0;
}

void Focal__DialMotion_grab(struct Focal__DialMotion *motion, float shown)
{
    if (motion->phase == FOCAL_DIAL_COASTING || motion->phase == FOCAL_DIAL_SETTLING) {
        motion->position = motion->target = shown;
        motion->phase = FOCAL_DIAL_IDLE;
        motion->velocity = 0.0f;
        motion->requested = 0;
    }
    if (motion->gliding) {
        motion->gliding = 0;
        motion->held = (int16_t)rounded(motion->position);
    }
}

void Focal__DialMotion_beginDrag(struct Focal__DialMotion *motion)
{
    motion->phase = FOCAL_DIAL_DRAGGING;
    motion->drag_start = motion->position;
    motion->held = (int16_t)rounded(motion->position);
    motion->requested = 0;
}

void Focal__DialMotion_drag(struct Focal__DialMotion *motion, float translation,
                            float spacing)
{
    const float last = motion->count ? (float)motion->count - 1.0f : 0.0f;
    float position = motion->drag_start - translation / spacing;
    if (position < 0.0f) position /= 3.0f;
    else if (position > last) position = last + (position - last) / 3.0f;
    motion->position = motion->target = position;
    hold(motion);
}

/* Ask for `curve` toward `target` from `start_ms`: from the position and
 * velocity held here, or, `from_here` 0, from wherever the flight under way
 * has it. */
static void request(struct Focal__DialMotion *motion, const struct Focal_Curve *curve,
                    float target, double start_ms, int from_here)
{
    struct Focal_Flight *flight = &motion->flight;
    /* A flight not handed over yet would have started from here. */
    if (motion->requested && (flight->flags & FOCAL_FLIGHT_SET_VALUE)) from_here = 1;
    *flight = (struct Focal_Flight){0};
    flight->curve = *curve;
    flight->target = target;
    flight->start_ms = start_ms;
    if (from_here) {
        flight->value = motion->position;
        flight->velocity = motion->velocity;
        flight->flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_SET_VELOCITY;
    }
    motion->target = target;
    motion->requested = 1;
}

static void settle_from(struct Focal__DialMotion *motion, double start_ms, int moving)
{
    const struct Focal_Curve settle = Focal_Curve_timed(
        motion->settle_ms ? (float)motion->settle_ms : SETTLE_MS, FOCAL_EASE_OUT_CUBIC);
    motion->phase = FOCAL_DIAL_SETTLING;
    motion->velocity = 0.0f;
    motion->held = (int16_t)Focal__DialMotion_step(motion);
    request(motion, &settle, (float)motion->held, start_ms, !moving);
}

void Focal__DialMotion_settle(struct Focal__DialMotion *motion, double now, int moving)
{
    settle_from(motion, now, moving);
}

void Focal__DialMotion_release(struct Focal__DialMotion *motion, float velocity,
                               float spacing, double now)
{
    if (magnitude(velocity) > COAST_START_PX_PER_S) {
        struct Focal_Curve coast = Focal_Curve_decay(COAST_DECAY_RATE,
                                                     COAST_STOP_PX_PER_S / spacing);
        struct Focal_CurveState state = {0};
        /* A release past those bounds coasts from there. */
        const float first = -0.4f, last = (float)motion->count - 0.6f;
        coast.limits = FOCAL_CURVE_CLAMP;
        coast.minimum = motion->position < first ? motion->position : first;
        coast.maximum = motion->position > last ? motion->position : last;
        motion->phase = FOCAL_DIAL_COASTING;
        motion->velocity = -velocity / spacing;
        request(motion, &coast, 0.0f, now, 1);
        state.value = motion->position;
        state.velocity = motion->velocity;
        motion->target = Focal_Curve_restValue(&coast, &state, 0.0f);
    } else settle_from(motion, now, 0);
}

void Focal__DialMotion_glide(struct Focal__DialMotion *motion, unsigned int step,
                             double now, int moving)
{
    motion->held = (int16_t)step;
    settle_from(motion, now, moving);
    motion->gliding = 1;
}

void Focal__DialMotion_refused(struct Focal__DialMotion *motion)
{
    motion->position = motion->target;
    if (motion->phase == FOCAL_DIAL_COASTING) hold(motion);
    Focal__DialMotion_rest(motion, Focal__DialMotion_step(motion), motion->count);
}

int Focal__DialMotion_takeFlight(struct Focal__DialMotion *motion, struct Focal_Flight *out)
{
    if (!motion->requested) return 0;
    *out = motion->flight;
    motion->requested = 0;
    return 1;
}

int Focal__DialMotion_shown(struct Focal__DialMotion *motion,
                            const struct Focal_AnimationValue *value)
{
    if (motion->phase != FOCAL_DIAL_COASTING && motion->phase != FOCAL_DIAL_SETTLING)
        return motion->phase == FOCAL_DIAL_DRAGGING;
    /* A flight asked for and not handed over yet starts from here. */
    if (motion->requested || !value) return 1;
    motion->position = value->value;
    motion->velocity = value->velocity;
    /* The held step moves while coasting; a settle lands on it. */
    if (motion->phase == FOCAL_DIAL_COASTING) hold(motion);
    if (value->phase != FOCAL_ANIMATION_REST) return 1;
    if (motion->phase == FOCAL_DIAL_COASTING) {
        /* At rest or stopped on a bound: settle from when it stopped. */
        settle_from(motion, value->rest_ms, 0);
        return 1;
    }
    motion->position = (float)motion->held;
    motion->velocity = 0.0f;
    motion->phase = FOCAL_DIAL_IDLE;
    motion->gliding = 0;
    return 0;
}
