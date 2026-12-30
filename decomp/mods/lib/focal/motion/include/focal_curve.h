#ifndef FOCAL_CURVE_H
#define FOCAL_CURVE_H

/* Curves (../../MOTION.md, "Curves"): how one value moves toward a target.
 * A spring, a decay or a timed ease, each advanced by one closed-form step
 * that is exact for any dt. A curve holds no state; the caller keeps a
 * struct Focal_CurveState per moving value. Values are in the caller's
 * units, velocities per second, times in milliseconds. */

#include <stdint.h>

enum Focal_CurveKind { FOCAL_CURVE_SPRING, FOCAL_CURVE_DECAY, FOCAL_CURVE_TIMED };
enum Focal_Easing { FOCAL_EASE_LINEAR, FOCAL_EASE_OUT_CUBIC, FOCAL_EASE_BEZIER };
enum {
    FOCAL_CURVE_CLAMP = 1 << 0,        /* the value never leaves minimum..maximum */
    FOCAL_CURVE_ACCELERATION = 1 << 1, /* SPRING: |acceleration| <= max_acceleration */
    FOCAL_CURVE_NO_OVERSHOOT = 1 << 2, /* SPRING: at rest the moment it crosses its target */
    FOCAL_CURVE_REST_NORM = 1 << 3,    /* SPRING: at rest when sqrt(e^2 + (v/omega)^2) <= rest_distance */
};

struct Focal_CurveState;

struct Focal_Curve {
    uint8_t kind;      /* enum Focal_CurveKind */
    uint8_t easing;    /* TIMED: enum Focal_Easing */
    uint8_t limits;    /* FOCAL_CURVE_* */
    float omega;       /* SPRING: undamped angular frequency, 1/s */
    float damping;     /* SPRING: ratio; 1 critical, <1 bounces, >1 two poles */
    float settle_damping; /* SPRING: ratio once it has turned; 0 keeps `damping` */
    float end_ms;      /* SPRING: at rest on its target once this long has run; 0 none */
    float rate;        /* DECAY: 1/s */
    float duration_ms; /* TIMED */
    float bezier[4];   /* TIMED, FOCAL_EASE_BEZIER: x1, y1, x2, y2 */
    float rest_distance, rest_velocity; /* SPRING: at rest within both. DECAY: rest_velocity */
    float minimum, maximum;
    float max_acceleration;
    /* The step of the form its constructor selected, reached through
     * Focal_Curve_step; a curve with none is at rest. Each form is its own
     * function, so a build that never constructs a bouncing spring or a
     * bezier does not link their code. */
    int (*step)(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                float target, float dt_ms, float *used_ms);
};

struct Focal_CurveState {
    float value, velocity;
    float from;        /* TIMED: where it started */
    float elapsed_ms;  /* since the flight began */
    uint8_t turned;    /* SPRING: the velocity has changed sign */
    uint8_t stopped;   /* by a clamp, on this step */
};

/* Advance `state` by dt_ms toward `target` in one closed-form step. Return 1
 * while moving. At rest the value is the target (SPRING, TIMED) or where it
 * stopped (DECAY) and the velocity is 0, except after a clamp stop, where
 * `stopped` is set and the velocity is the one it had at the bound.
 * *used_ms, when not null, is the part of dt consumed before a clamp stop
 * (dt otherwise), so the caller can give the rest of the frame to another
 * curve.
 *
 * dt < 0 is 0, and dt == 0 runs the rest tests only, without the clamp. A
 * spring with omega <= 0 or a decay with rate <= 0 is at rest where it is.
 * A spring within 1e-3 of damping 1 is critical. A spring step applies, in
 * order: the acceleration limit, the clamp, end_ms,
 * FOCAL_CURVE_NO_OVERSHOOT, the rest test, then `turned`. A value outside
 * its clamp when a step of dt > 0 begins stops on the nearer bound at once.
 * A TIMED curve is not clamped and keeps velocity 0. */
int Focal_Curve_step(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                     float target, float dt_ms, float *used_ms);
/* Where it comes to rest from `state`: the target for SPRING and TIMED; for
 * DECAY value + (velocity - sign(velocity) * rest_velocity) / rate inside
 * the clamp, or the value itself when |velocity| <= rest_velocity. */
float Focal_Curve_restValue(const struct Focal_Curve *curve,
                            const struct Focal_CurveState *state, float target);

/* Constructors leave everything they do not name at 0: no limits, no end
 * time, and rest_distance = rest_velocity = 0, with which a spring rests
 * only by end_ms or FOCAL_CURVE_NO_OVERSHOOT. */
/* A spring without a bounce: critical at damping 1 and two poles above it.
 * It has no bouncing form; a damping below 1 steps as critical. */
struct Focal_Curve Focal_Curve_spring(float omega, float damping);
/* Fluid Kit's parameters: omega = 2 pi / duration, damping = 1 - bounce,
 * settle_damping = 1 - settle_bounce. The spring that bounces; it steps
 * every damping. */
struct Focal_Curve Focal_Curve_springBounce(float duration_s, float bounce, float settle_bounce);
/* omega = sqrt(slow * fast), damping = (slow + fast) / (2 omega) */
struct Focal_Curve Focal_Curve_springPoles(float slow, float fast);
struct Focal_Curve Focal_Curve_decay(float rate, float stop_velocity);
/* FOCAL_EASE_LINEAR or FOCAL_EASE_OUT_CUBIC. */
struct Focal_Curve Focal_Curve_timed(float duration_ms, enum Focal_Easing easing);
/* A cubic bezier timing curve through (x1, y1) and (x2, y2). */
struct Focal_Curve Focal_Curve_bezier(float duration_ms, float x1, float y1, float x2, float y2);

#endif
