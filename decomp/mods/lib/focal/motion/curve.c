/* Curves; the contract is in include/focal_curve.h and ../MOTION.md. Each
 * form's step is its own function, reached only from the constructor that
 * selects it, so the linker drops the forms a build never constructs. */
#include "focal_curve.h"

#include "focal_motion_math.h"
#include "motion_internal.h"

/* Within this of damping 1 the bouncing and two-pole forms cancel badly. */
#define CRITICAL_BAND 1e-3f
#define BISECTIONS 16u
/* Helpers that several steps share stay out of line, so that each is linked
 * once. */
#define SHARED __attribute__((noinline))

/* A spring's displacement from its target and its velocity. */
struct flight { float e, v; };

/* A spring's closed form: where `from` is after t seconds. */
typedef struct flight (*spring_form)(float w, float z, struct flight from, float t);

/* One spring step: constant acceleration until `release` seconds while the
 * limit binds, the closed form from there. */
struct plan {
    spring_form form;
    float omega, damping;
    struct flight from;
    float acceleration, release;
    int limited;
};

static float magnitude(float x)
{
    return x < 0.0f ? -x : x;
}

static int sign(float x)
{
    return x > 0.0f ? 1 : x < 0.0f ? -1 : 0;
}

/* ---- Spring forms -------------------------------------------------------- */

static struct flight critical_at(float w, struct flight from, float t)
{
    const float d = Focal_expNegative(-w * t);
    const float b = from.v + w * from.e;
    struct flight to;
    to.e = (from.e + b * t) * d;
    to.v = (from.v - w * b * t) * d;
    return to;
}

static struct flight poles_at(float w, float z, struct flight from, float t)
{
    const float spread = Focal_squareRoot(z * z - 1.0f);
    const float p1 = w * (z - spread), p2 = w * (z + spread);
    const float a = (from.v + p2 * from.e) / (p2 - p1);
    const float b = (-from.v - p1 * from.e) / (p2 - p1);
    const float d1 = Focal_expNegative(-p1 * t), d2 = Focal_expNegative(-p2 * t);
    struct flight to;
    to.e = a * d1 + b * d2;
    to.v = -p1 * a * d1 - p2 * b * d2;
    return to;
}

static struct flight bouncing_at(float w, float z, struct flight from, float t)
{
    const float wd = w * Focal_squareRoot(1.0f - z * z);
    const struct Focal_SinCos turn = Focal_sinCos(wd * t);
    const float d = Focal_expNegative(-z * w * t);
    struct flight to;
    to.e = d * (from.e * turn.cos + ((from.v + z * w * from.e) / wd) * turn.sin);
    to.v = d * (from.v * turn.cos - ((z * w * from.v + w * w * from.e) / wd) * turn.sin);
    return to;
}

/* The forms of a spring without a bounce: critical, and two poles above it.
 * It has no sine, so a damping below 1 is critical here too. */
static struct flight damped_at(float w, float z, struct flight from, float t)
{
    if (z < 1.0f + CRITICAL_BAND) return critical_at(w, from, t);
    return poles_at(w, z, from, t);
}

/* Every form. */
static struct flight any_at(float w, float z, struct flight from, float t)
{
    if (z <= 1.0f - CRITICAL_BAND) return bouncing_at(w, z, from, t);
    return damped_at(w, z, from, t);
}

/* ---- The spring step ------------------------------------------------------ */

static struct flight accelerated(struct flight from, float acceleration, float t)
{
    struct flight to;
    to.e = from.e + from.v * t + 0.5f * acceleration * t * t;
    to.v = from.v + acceleration * t;
    return to;
}

static SHARED struct flight plan_at(const struct plan *plan, float t)
{
    if (!plan->limited) return plan->form(plan->omega, plan->damping, plan->from, t);
    if (t <= plan->release) return accelerated(plan->from, plan->acceleration, t);
    return plan->form(plan->omega, plan->damping,
                      accelerated(plan->from, plan->acceleration, plan->release),
                      t - plan->release);
}

/* The smallest root in (0, limit] of q2 t^2 + q1 t + q0, or `limit`. */
static float smallest_root(float q2, float q1, float q0, float limit)
{
    float best = limit, discriminant, half, t;
    if (q2 == 0.0f) {
        if (q1 != 0.0f) {
            t = -q0 / q1;
            if (t > 0.0f && t < best) best = t;
        }
        return best;
    }
    discriminant = q1 * q1 - 4.0f * q2 * q0;
    if (discriminant < 0.0f) return best;
    half = Focal_squareRoot(discriminant);
    half = -0.5f * (q1 + (q1 < 0.0f ? -half : half));
    t = half / q2;
    if (t > 0.0f && t < best) best = t;
    if (half != 0.0f) {
        t = q0 / half;
        if (t > 0.0f && t < best) best = t;
    }
    return best;
}

static void plan_spring(struct plan *plan, const struct Focal_Curve *curve, spring_form form,
                        float w, float z, struct flight from, float t)
{
    const float wanted = -(w * w) * from.e - 2.0f * z * w * from.v;
    plan->form = form;
    plan->omega = w;
    plan->damping = z;
    plan->from = from;
    plan->acceleration = 0.0f;
    plan->release = 0.0f;
    plan->limited = (curve->limits & FOCAL_CURVE_ACCELERATION) &&
        magnitude(wanted) > curve->max_acceleration;
    if (!plan->limited) return;
    plan->acceleration = wanted > 0.0f ? curve->max_acceleration : -curve->max_acceleration;
    /* The limit stops binding where the spring's own acceleration, along the
     * constant-acceleration path, comes down to the limit:
     * -(w^2)(e + v t + A t^2 / 2) - 2 z w (v + A t) = A. */
    plan->release = smallest_root(0.5f * w * w * plan->acceleration,
        w * w * from.v + 2.0f * z * w * plan->acceleration,
        plan->acceleration - wanted, t);
}

static int spring_rests(const struct Focal_Curve *curve, float w, struct flight at)
{
    if (curve->limits & FOCAL_CURVE_REST_NORM) {
        /* What is left of the swing: the distance and the speed as a
         * distance (Fluid Kit's test). */
        const float speed = at.v / w;
        return Focal_squareRoot(at.e * at.e + speed * speed) <= curve->rest_distance;
    }
    return magnitude(at.e) <= curve->rest_distance &&
        magnitude(at.v) <= curve->rest_velocity;
}

/* A value already outside its clamp stops on the nearer bound before it
 * moves. */
static int stops_outside(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                         float *used_ms)
{
    if (!(curve->limits & FOCAL_CURVE_CLAMP) ||
        (state->value >= curve->minimum && state->value <= curve->maximum)) return 0;
    state->value = state->value < curve->minimum ? curve->minimum : curve->maximum;
    state->stopped = 1;
    *used_ms = 0.0f;
    return 1;
}

static int spring_step(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                       float target, float dt_ms, float *used_ms, spring_form form)
{
    const float w = curve->omega;
    const float z = state->turned && curve->settle_damping != 0.0f ?
        curve->settle_damping : curve->damping;
    const float t = dt_ms * 0.001f;
    struct flight from, to;
    int rests = 0, passes = 0;
    if (!(w > 0.0f)) {
        state->velocity = 0.0f;
        return FOCAL__CURVE_AT_REST;
    }
    if (t > 0.0f && stops_outside(curve, state, used_ms)) return FOCAL__CURVE_AT_REST;
    from.e = state->value - target;
    from.v = state->velocity;
    to = from;
    if (t > 0.0f) {
        struct plan plan;
        plan_spring(&plan, curve, form, w, z, from, t);
        to = plan_at(&plan, t);
        if (curve->limits & FOCAL_CURVE_CLAMP) {
            const int below = target + to.e < curve->minimum;
            if (below || target + to.e > curve->maximum) {
                const float bound = below ? curve->minimum : curve->maximum;
                float low = 0.0f, high = t;
                unsigned int i;
                for (i = 0; i < BISECTIONS; ++i) {
                    const float middle = (low + high) * 0.5f;
                    const float value = target + plan_at(&plan, middle).e;
                    if (below ? value < bound : value > bound) high = middle;
                    else low = middle;
                }
                state->value = bound;
                state->velocity = plan_at(&plan, high).v;
                state->stopped = 1;
                state->elapsed_ms += high * 1000.0f;
                *used_ms = high * 1000.0f;
                return FOCAL__CURVE_AT_REST;
            }
        }
    }
    state->elapsed_ms += dt_ms;
    if (curve->end_ms > 0.0f && state->elapsed_ms >= curve->end_ms) rests = 1;
    else if ((curve->limits & FOCAL_CURVE_NO_OVERSHOOT) && from.e * to.e <= 0.0f) rests = 1;
    else passes = spring_rests(curve, w, to);
    if (rests) {
        to.e = 0.0f;
        to.v = 0.0f;
    }
    state->value = target + to.e;
    state->velocity = to.v;
    if (from.v != 0.0f && sign(to.v) != sign(from.v)) state->turned = 1;
    return rests ? FOCAL__CURVE_AT_REST : passes ? FOCAL__CURVE_PASSES : FOCAL__CURVE_MOVING;
}

/* ---- The step of each form ------------------------------------------------ */

static int step_damped(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                       float target, float dt_ms, float *used_ms)
{
    return spring_step(curve, state, target, dt_ms, used_ms, damped_at);
}

static int step_bouncing(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                         float target, float dt_ms, float *used_ms)
{
    return spring_step(curve, state, target, dt_ms, used_ms, any_at);
}

static int step_decay(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                      float target, float dt_ms, float *used_ms)
{
    const float rate = curve->rate, v = state->velocity;
    const float t = dt_ms * 0.001f;
    float d, value, velocity;
    int result = FOCAL__CURVE_MOVING;
    (void)target;
    if (!(rate > 0.0f) || magnitude(v) <= curve->rest_velocity) {
        state->velocity = 0.0f;
        return FOCAL__CURVE_AT_REST;
    }
    if (!(t > 0.0f)) return FOCAL__CURVE_MOVING;
    if (stops_outside(curve, state, used_ms)) return FOCAL__CURVE_AT_REST;
    d = Focal_expNegative(-rate * t);
    velocity = v * d;
    if (magnitude(velocity) <= curve->rest_velocity) {
        /* The step reaches the time the speed comes down to rest_velocity. */
        value = state->value +
            (v - (v < 0.0f ? -curve->rest_velocity : curve->rest_velocity)) / rate;
        velocity = 0.0f;
        result = FOCAL__CURVE_AT_REST;
    } else {
        value = state->value + v * (1.0f - d) / rate;
    }
    if ((curve->limits & FOCAL_CURVE_CLAMP) &&
        (value < curve->minimum || value > curve->maximum)) {
        const float bound = value < curve->minimum ? curve->minimum : curve->maximum;
        /* 1 - exp(-rate t) at the bound, which gives the time and the
         * velocity there exactly. */
        const float covered = rate * (bound - state->value) / v;
        float reached = -Focal_logPositive(1.0f - covered) / rate;
        if (!(reached < t)) reached = t;
        state->value = bound;
        state->velocity = v * (1.0f - covered);
        state->stopped = 1;
        state->elapsed_ms += reached * 1000.0f;
        *used_ms = reached * 1000.0f;
        return FOCAL__CURVE_AT_REST;
    }
    state->value = value;
    state->velocity = velocity;
    state->elapsed_ms += dt_ms;
    return result;
}

/* A timed step: the eased fraction of the way from where it started. */
static SHARED int timed_step(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                             float target, float dt_ms,
                             float (*ease)(const struct Focal_Curve *curve, float u))
{
    state->elapsed_ms += dt_ms;
    if (!(curve->duration_ms > 0.0f) || state->elapsed_ms >= curve->duration_ms) {
        state->value = target;
        state->velocity = 0.0f;
        return FOCAL__CURVE_AT_REST;
    }
    if (dt_ms > 0.0f)
        state->value = state->from + (target - state->from) *
            ease(curve, state->elapsed_ms / curve->duration_ms);
    return FOCAL__CURVE_MOVING;
}

static float ease_plain(const struct Focal_Curve *curve, float u)
{
    const float left = 1.0f - u;
    return curve->easing == FOCAL_EASE_OUT_CUBIC ? 1.0f - left * left * left : u;
}

static SHARED float bezier_axis(float a, float b, float t)
{
    const float inverse = 1.0f - t;
    return 3.0f * inverse * inverse * t * a + 3.0f * inverse * t * t * b + t * t * t;
}

static float ease_bezier(const struct Focal_Curve *curve, float u)
{
    float low = 0.0f, high = 1.0f, t = u;
    unsigned int i;
    if (u <= 0.0f) return 0.0f;
    for (i = 0; i < BISECTIONS; ++i) {
        if (bezier_axis(curve->bezier[0], curve->bezier[2], t) < u) low = t;
        else high = t;
        t = (low + high) * 0.5f;
    }
    return bezier_axis(curve->bezier[1], curve->bezier[3], t);
}

static int step_timed(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                      float target, float dt_ms, float *used_ms)
{
    (void)used_ms;
    return timed_step(curve, state, target, dt_ms, ease_plain);
}

static int step_bezier(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                       float target, float dt_ms, float *used_ms)
{
    (void)used_ms;
    return timed_step(curve, state, target, dt_ms, ease_bezier);
}

/* ---- Stepping ------------------------------------------------------------- */

int Focal__Curve_run(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                     float target, float dt_ms, float *used_ms)
{
    float used;
    int result = FOCAL__CURVE_AT_REST;
    if (!(dt_ms > 0.0f)) dt_ms = 0.0f;
    used = dt_ms;
    state->stopped = 0;
    if (curve->step) result = curve->step(curve, state, target, dt_ms, &used);
    else state->velocity = 0.0f;
    if (used_ms) *used_ms = used;
    return result;
}

int Focal_Curve_step(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                     float target, float dt_ms, float *used_ms)
{
    const float before = state->velocity;
    const int result = Focal__Curve_run(curve, state, target, dt_ms, used_ms);
    if (result == FOCAL__CURVE_PASSES) {
        /* Within its rest test: at rest on its target. Coming to rest from
         * a velocity is a turn, as any change of its sign is. */
        state->value = target;
        state->velocity = 0.0f;
        if (before != 0.0f) state->turned = 1;
    }
    return result == FOCAL__CURVE_MOVING;
}

float Focal_Curve_restValue(const struct Focal_Curve *curve,
                            const struct Focal_CurveState *state, float target)
{
    const float v = state->velocity;
    float rest;
    if (curve->kind != FOCAL_CURVE_DECAY) return target;
    if (!(curve->rate > 0.0f) || magnitude(v) <= curve->rest_velocity) return state->value;
    rest = state->value + (v - (v < 0.0f ? -curve->rest_velocity : curve->rest_velocity)) /
        curve->rate;
    if (curve->limits & FOCAL_CURVE_CLAMP) {
        if (rest < curve->minimum) rest = curve->minimum;
        if (rest > curve->maximum) rest = curve->maximum;
    }
    return rest;
}

/* ---- Constructors --------------------------------------------------------- */

typedef int (*curve_step)(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                          float target, float dt_ms, float *used_ms);

/* A curve of `kind` with everything else at 0. Inlined, so that each
 * constructor fills the caller's curve in place: out of line, returning it
 * would copy the struct through memcpy, which this library does not link. */
static inline __attribute__((always_inline)) struct Focal_Curve blank(enum Focal_CurveKind kind,
                                                                      curve_step step)
{
    struct Focal_Curve curve;
    curve.kind = (uint8_t)kind;
    curve.easing = FOCAL_EASE_LINEAR;
    curve.limits = 0;
    curve.omega = curve.damping = curve.settle_damping = curve.end_ms = 0.0f;
    curve.rate = curve.duration_ms = 0.0f;
    curve.bezier[0] = curve.bezier[1] = curve.bezier[2] = curve.bezier[3] = 0.0f;
    curve.rest_distance = curve.rest_velocity = 0.0f;
    curve.minimum = curve.maximum = curve.max_acceleration = 0.0f;
    curve.step = step;
    return curve;
}

struct Focal_Curve Focal_Curve_spring(float omega, float damping)
{
    struct Focal_Curve curve = blank(FOCAL_CURVE_SPRING, step_damped);
    curve.omega = omega;
    curve.damping = damping;
    return curve;
}

struct Focal_Curve Focal_Curve_springBounce(float duration_s, float bounce, float settle_bounce)
{
    struct Focal_Curve curve = blank(FOCAL_CURVE_SPRING, step_bouncing);
    curve.omega = duration_s > 0.0f ? 6.28318530717958647692f / duration_s : 0.0f;
    curve.damping = 1.0f - bounce;
    curve.settle_damping = 1.0f - settle_bounce;
    return curve;
}

struct Focal_Curve Focal_Curve_springPoles(float slow, float fast)
{
    struct Focal_Curve curve = blank(FOCAL_CURVE_SPRING, step_damped);
    curve.omega = Focal_squareRoot(slow * fast);
    curve.damping = curve.omega > 0.0f ? (slow + fast) / (2.0f * curve.omega) : 0.0f;
    return curve;
}

struct Focal_Curve Focal_Curve_decay(float rate, float stop_velocity)
{
    struct Focal_Curve curve = blank(FOCAL_CURVE_DECAY, step_decay);
    curve.rate = rate;
    curve.rest_velocity = stop_velocity;
    return curve;
}

struct Focal_Curve Focal_Curve_timed(float duration_ms, enum Focal_Easing easing)
{
    struct Focal_Curve curve = blank(FOCAL_CURVE_TIMED, step_timed);
    curve.duration_ms = duration_ms;
    /* It takes no bezier: anything but the ease-out is linear. */
    if (easing == FOCAL_EASE_OUT_CUBIC) curve.easing = FOCAL_EASE_OUT_CUBIC;
    return curve;
}

struct Focal_Curve Focal_Curve_bezier(float duration_ms, float x1, float y1, float x2, float y2)
{
    struct Focal_Curve curve = blank(FOCAL_CURVE_TIMED, step_bezier);
    curve.duration_ms = duration_ms;
    curve.easing = FOCAL_EASE_BEZIER;
    curve.bezier[0] = x1;
    curve.bezier[1] = y1;
    curve.bezier[2] = x2;
    curve.bezier[3] = y2;
    return curve;
}
