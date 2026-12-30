/* Host checks for curves: each closed form against a reference integration
 * at 0.01 ms steps, a step of dt against two of dt / 2, rest prediction,
 * clamp stops, and each exact rule of a step in ../../MOTION.md. */
#include "focal_curve.h"

#include "utest.h"
#include <math.h>

#define REFERENCE_STEP 1e-5 /* seconds */

static const float FRAMES_MS[] = {1.0f, 16.0f, 18.0f, 33.0f, 100.0f};
#define FRAME_COUNT (sizeof FRAMES_MS / sizeof FRAMES_MS[0])

struct reference { double value, velocity; };

static double spring_acceleration(double w, double z, double limit, double e, double v)
{
    double a = -w * w * e - 2.0 * z * w * v;
    if (limit > 0.0 && a > limit) a = limit;
    if (limit > 0.0 && a < -limit) a = -limit;
    return a;
}

/* Runge-Kutta over `seconds` of e'' = -(w^2) e - 2 z w e', the acceleration
 * within +-limit when limit > 0. `at` holds the displacement from the target. */
static void reference_spring(struct reference *at, double w, double z, double limit,
                             double seconds)
{
    const long steps = lround(seconds / REFERENCE_STEP);
    const double h = seconds / (double)steps;
    long i;
    for (i = 0; i < steps; ++i) {
        const double e = at->value, v = at->velocity;
        const double a1 = spring_acceleration(w, z, limit, e, v);
        const double a2 = spring_acceleration(w, z, limit, e + 0.5 * h * v, v + 0.5 * h * a1);
        const double a3 = spring_acceleration(w, z, limit, e + 0.5 * h * (v + 0.5 * h * a1),
                                              v + 0.5 * h * a2);
        const double a4 = spring_acceleration(w, z, limit, e + h * (v + 0.5 * h * a2),
                                              v + h * a3);
        at->value = e + h * (v + h * (a1 + a2 + a3) / 6.0);
        at->velocity = v + h * (a1 + 2.0 * a2 + 2.0 * a3 + a4) / 6.0;
    }
}

/* The same for x' = v, v' = -rate v. */
static void reference_decay(struct reference *at, double rate, double seconds)
{
    const long steps = lround(seconds / REFERENCE_STEP);
    const double h = seconds / (double)steps;
    long i;
    for (i = 0; i < steps; ++i) {
        const double v = at->velocity;
        const double k1 = -rate * v, k2 = -rate * (v + 0.5 * h * k1);
        const double k3 = -rate * (v + 0.5 * h * k2), k4 = -rate * (v + h * k3);
        at->value += h * (v + h * (k1 + k2 + k3) / 6.0);
        at->velocity = v + h * (k1 + 2.0 * k2 + 2.0 * k3 + k4) / 6.0;
    }
}

static double reference_bezier_axis(double a, double b, double t)
{
    const double inverse = 1.0 - t;
    return 3.0 * inverse * inverse * t * a + 3.0 * inverse * t * t * b + t * t * t;
}

static double reference_ease(enum Focal_Easing easing, const float *bezier, double u)
{
    double low = 0.0, high = 1.0;
    int i;
    if (easing == FOCAL_EASE_LINEAR) return u;
    if (easing == FOCAL_EASE_OUT_CUBIC) return 1.0 - (1.0 - u) * (1.0 - u) * (1.0 - u);
    for (i = 0; i < 60; ++i) {
        const double middle = 0.5 * (low + high);
        if (reference_bezier_axis(bezier[0], bezier[2], middle) < u) low = middle;
        else high = middle;
    }
    return reference_bezier_axis(bezier[1], bezier[3], 0.5 * (low + high));
}

/* A spring that bounces, by its frequency and damping; settle_damping 0. */
static struct Focal_Curve bouncing_spring(float omega, float damping)
{
    struct Focal_Curve curve = Focal_Curve_springBounce(1.0f, 0.0f, 0.0f);
    curve.omega = omega;
    curve.damping = damping;
    curve.settle_damping = 0.0f;
    return curve;
}

static struct Focal_CurveState state_at(float value, float velocity)
{
    struct Focal_CurveState state = {0};
    state.value = state.from = value;
    state.velocity = velocity;
    return state;
}

/* The largest difference, as a fraction of `travel`, between a spring
 * stepped at dt_ms and the reference, over `seconds`. */
static double spring_error(const struct Focal_Curve *curve, float e0, float v0,
                           float dt_ms, double seconds, double travel)
{
    const float target = 40.0f;
    struct Focal_CurveState state = state_at(target + e0, v0);
    struct reference reference = {e0, v0};
    const double limit = curve->limits & FOCAL_CURVE_ACCELERATION ?
        (double)curve->max_acceleration : 0.0;
    double worst = 0.0, time = 0.0;
    while (time < seconds) {
        double error;
        Focal_Curve_step(curve, &state, target, dt_ms, 0);
        reference_spring(&reference, curve->omega, curve->damping, limit, dt_ms * 0.001);
        time += dt_ms * 0.001;
        error = fabs((double)(state.value - target) - reference.value) / travel;
        if (error > worst) worst = error;
        error = fabs((double)state.velocity - reference.velocity) / (travel * curve->omega);
        if (error > worst) worst = error;
    }
    return worst;
}

/* ---- Closed forms against the reference -------------------------------- */

UTEST(curve, critical_spring_matches_reference)
{
    const struct Focal_Curve curve = Focal_Curve_spring(18.2574f, 1.0f);
    unsigned int i;
    for (i = 0; i < FRAME_COUNT; ++i) {
        EXPECT_LT(spring_error(&curve, 320.0f, 0.0f, FRAMES_MS[i], 1.0, 320.0), 1e-3);
        EXPECT_LT(spring_error(&curve, 320.0f, -4000.0f, FRAMES_MS[i], 1.0, 320.0), 1e-3);
        EXPECT_LT(spring_error(&curve, -80.0f, -3000.0f, FRAMES_MS[i], 1.0, 250.0), 1e-3);
    }
}

UTEST(curve, bouncing_spring_matches_reference)
{
    const struct Focal_Curve curve = Focal_Curve_springBounce(0.36f, 0.30f, 0.0f);
    const struct Focal_Curve loose = bouncing_spring(25.0f, 0.2f);
    unsigned int i;
    for (i = 0; i < FRAME_COUNT; ++i) {
        /* Before the first turn, where settle_damping takes over. */
        EXPECT_LT(spring_error(&curve, 100.0f, 0.0f, FRAMES_MS[i], 0.1, 100.0), 1e-3);
        EXPECT_LT(spring_error(&loose, 100.0f, 0.0f, FRAMES_MS[i], 1.5, 100.0), 1e-3);
        EXPECT_LT(spring_error(&loose, 10.0f, 2500.0f, FRAMES_MS[i], 1.5, 100.0), 1e-3);
    }
}

UTEST(curve, two_pole_spring_matches_reference)
{
    const struct Focal_Curve curve = Focal_Curve_springPoles(6.372f, 96.1008f);
    unsigned int i;
    for (i = 0; i < FRAME_COUNT; ++i) {
        EXPECT_LT(spring_error(&curve, 60.0f, 0.0f, FRAMES_MS[i], 1.5, 60.0), 1e-3);
        EXPECT_LT(spring_error(&curve, 60.0f, -900.0f, FRAMES_MS[i], 1.5, 60.0), 1e-3);
        EXPECT_LT(spring_error(&curve, -5.0f, 1200.0f, FRAMES_MS[i], 1.5, 20.0), 1e-3);
    }
}

UTEST(curve, acceleration_limited_spring_matches_reference)
{
    struct Focal_Curve curve = Focal_Curve_springPoles(6.372f, 96.1008f);
    unsigned int i;
    curve.limits = FOCAL_CURVE_ACCELERATION;
    curve.max_acceleration = 56887.0f;
    for (i = 0; i < FRAME_COUNT; ++i) {
        /* Far enough that the limit binds from the start; it releases
         * inside a step. */
        EXPECT_LT(spring_error(&curve, -2000.0f, 0.0f, FRAMES_MS[i], 1.5, 2000.0), 1e-3);
        EXPECT_LT(spring_error(&curve, 600.0f, 0.0f, FRAMES_MS[i], 1.5, 600.0), 1e-3);
    }
}

UTEST(curve, decay_matches_reference)
{
    const struct Focal_Curve curve = Focal_Curve_decay(2.002f, 0.0f);
    unsigned int i;
    for (i = 0; i < FRAME_COUNT; ++i) {
        struct Focal_CurveState state = state_at(100.0f, 3000.0f);
        struct reference reference = {100.0, 3000.0};
        const double travel = 3000.0 / 2.002;
        double time = 0.0;
        while (time < 2.0) {
            EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, FRAMES_MS[i], 0));
            reference_decay(&reference, 2.002, FRAMES_MS[i] * 0.001);
            time += FRAMES_MS[i] * 0.001;
            EXPECT_LT(fabs((double)state.value - reference.value) / travel, 1e-3);
            EXPECT_LT(fabs((double)state.velocity - reference.velocity) / 3000.0, 1e-3);
        }
    }
}

UTEST(curve, timed_matches_reference)
{
    const enum Focal_Easing easings[] = {FOCAL_EASE_LINEAR, FOCAL_EASE_OUT_CUBIC,
                                         FOCAL_EASE_BEZIER};
    unsigned int i, j;
    for (j = 0; j < 3; ++j) {
        const struct Focal_Curve curve = easings[j] == FOCAL_EASE_BEZIER ?
            Focal_Curve_bezier(250.0f, 0.42f, 0.0f, 0.58f, 1.0f) :
            Focal_Curve_timed(250.0f, easings[j]);
        for (i = 0; i < FRAME_COUNT; ++i) {
            struct Focal_CurveState state = state_at(20.0f, 0.0f);
            double elapsed = 0.0;
            for (;;) {
                const int moving = Focal_Curve_step(&curve, &state, 220.0f, FRAMES_MS[i], 0);
                double expected;
                elapsed += FRAMES_MS[i];
                expected = elapsed >= 250.0 ? 220.0 :
                    20.0 + 200.0 * reference_ease(easings[j], curve.bezier, elapsed / 250.0);
                EXPECT_LT(fabs((double)state.value - expected) / 200.0, 1e-3);
                EXPECT_EQ(moving, elapsed < 250.0);
                if (!moving) break;
            }
            EXPECT_EQ(state.value, 220.0f);
        }
    }
}

/* ---- One step of dt against two of dt / 2 ------------------------------ */

static void expect_halves_agree(int *utest_result, const struct Focal_Curve *curve,
                                float value, float velocity, float target, float dt_ms,
                                float tolerance)
{
    struct Focal_CurveState whole = state_at(value, velocity);
    struct Focal_CurveState halves = whole;
    float whole_used = 0.0f, first_used = 0.0f, second_used = 0.0f;
    const int whole_moving = Focal_Curve_step(curve, &whole, target, dt_ms, &whole_used);
    int halves_moving = Focal_Curve_step(curve, &halves, target, dt_ms * 0.5f, &first_used);
    if (halves_moving)
        halves_moving = Focal_Curve_step(curve, &halves, target, dt_ms * 0.5f, &second_used);
    EXPECT_EQ(whole_moving, halves_moving);
    EXPECT_EQ(whole.stopped, halves.stopped);
    EXPECT_NEAR(whole.value, halves.value, tolerance);
    EXPECT_NEAR(whole.velocity, halves.velocity, tolerance * 100.0f);
    /* A motion that comes to rest in the first half takes no second half. */
    if (second_used == 0.0f && !halves_moving && !halves.stopped) return;
    EXPECT_NEAR(whole_used, first_used + second_used, dt_ms * 1e-3f);
    EXPECT_NEAR(whole.elapsed_ms, halves.elapsed_ms, dt_ms * 1e-3f);
}

UTEST(curve, a_step_equals_two_half_steps)
{
    const struct Focal_Curve critical = Focal_Curve_spring(18.2574f, 1.0f);
    const struct Focal_Curve bouncing = bouncing_spring(25.0f, 0.2f);
    const struct Focal_Curve poles = Focal_Curve_springPoles(6.372f, 96.1008f);
    const struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    const struct Focal_Curve linear = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    const struct Focal_Curve cubic = Focal_Curve_timed(200.0f, FOCAL_EASE_OUT_CUBIC);
    const struct Focal_Curve bezier = Focal_Curve_bezier(200.0f, 0.42f, 0.0f, 0.58f, 1.0f);
    struct Focal_Curve limited = poles;
    unsigned int i;
    limited.limits = FOCAL_CURVE_ACCELERATION;
    limited.max_acceleration = 56887.0f;
    for (i = 0; i < FRAME_COUNT; ++i) {
        const float dt = FRAMES_MS[i];
        expect_halves_agree(utest_result, &critical, 320.0f, -900.0f, 0.0f, dt, 1e-3f);
        /* 0.2 damping first turns after 128 ms: only the 100 ms step is
         * near it, and it does not cross. */
        expect_halves_agree(utest_result, &bouncing, 100.0f, 0.0f, 0.0f, dt, 1e-3f);
        expect_halves_agree(utest_result, &poles, 60.0f, -900.0f, 0.0f, dt, 1e-3f);
        /* The limit binds at the start of the step and of its second half. */
        expect_halves_agree(utest_result, &limited, -2000.0f, 0.0f, 0.0f, dt, 5e-3f);
        expect_halves_agree(utest_result, &decay, 100.0f, 3000.0f, 0.0f, dt, 1e-3f);
        expect_halves_agree(utest_result, &linear, 0.0f, 0.0f, 100.0f, dt, 1e-3f);
        expect_halves_agree(utest_result, &cubic, 0.0f, 0.0f, 100.0f, dt, 1e-3f);
        expect_halves_agree(utest_result, &bezier, 0.0f, 0.0f, 100.0f, dt, 2e-3f);
    }
}

UTEST(curve, a_step_equals_two_half_steps_with_a_clamp)
{
    struct Focal_Curve spring = Focal_Curve_spring(10.9096f, 1.0f);
    struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    spring.limits = decay.limits = FOCAL_CURVE_CLAMP;
    spring.minimum = decay.minimum = 0.0f;
    spring.maximum = decay.maximum = 500.0f;
    /* The bound is reached in the first half, in the second, and not at all. */
    expect_halves_agree(utest_result, &spring, 480.0f, 4000.0f, 300.0f, 18.0f, 1e-3f);
    expect_halves_agree(utest_result, &spring, 440.0f, 4000.0f, 300.0f, 18.0f, 1e-3f);
    expect_halves_agree(utest_result, &spring, 200.0f, 4000.0f, 300.0f, 18.0f, 1e-3f);
    expect_halves_agree(utest_result, &decay, 480.0f, 3000.0f, 0.0f, 18.0f, 1e-3f);
    expect_halves_agree(utest_result, &decay, 460.0f, 3000.0f, 0.0f, 18.0f, 1e-3f);
    expect_halves_agree(utest_result, &decay, 20.0f, -3000.0f, 0.0f, 18.0f, 1e-3f);
    expect_halves_agree(utest_result, &decay, 200.0f, 3000.0f, 0.0f, 18.0f, 1e-3f);
}

UTEST(curve, a_step_equals_two_half_steps_with_decay_rest)
{
    const struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    /* It comes to rest 3.1 ms, 12.3 ms and 30.9 ms into the step. */
    expect_halves_agree(utest_result, &decay, 100.0f, 17.78f, 0.0f, 18.0f, 1e-4f);
    expect_halves_agree(utest_result, &decay, 100.0f, -18.11f, 0.0f, 18.0f, 1e-4f);
    expect_halves_agree(utest_result, &decay, 100.0f, 18.8f, 0.0f, 33.0f, 1e-4f);
}

/* ---- Rest prediction ---------------------------------------------------- */

UTEST(curve, rest_prediction_equals_the_value_reached)
{
    const struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    struct Focal_Curve clamped = decay;
    struct Focal_Curve spring = Focal_Curve_spring(18.2574f, 1.0f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_OUT_CUBIC);
    struct Focal_CurveState state;
    float predicted;
    unsigned int i;
    for (i = 0; i < FRAME_COUNT; ++i) {
        state = state_at(100.0f, -2600.0f);
        predicted = Focal_Curve_restValue(&decay, &state, 0.0f);
        EXPECT_NEAR(predicted, 100.0f - (2600.0f - 17.67f) / 2.002f, 1e-2f);
        while (Focal_Curve_step(&decay, &state, 0.0f, FRAMES_MS[i], 0)) {
            /* The prediction holds along the way. */
            EXPECT_NEAR(Focal_Curve_restValue(&decay, &state, 0.0f), predicted, 0.05f);
        }
        EXPECT_NEAR(state.value, predicted, 0.05f);
        EXPECT_EQ(state.velocity, 0.0f);
        EXPECT_FALSE(state.stopped);
        EXPECT_EQ(Focal_Curve_restValue(&decay, &state, 0.0f), state.value);
    }

    clamped.limits = FOCAL_CURVE_CLAMP;
    clamped.minimum = -300.0f;
    clamped.maximum = 900.0f;
    state = state_at(100.0f, -2600.0f);
    EXPECT_EQ(Focal_Curve_restValue(&clamped, &state, 0.0f), -300.0f);
    while (Focal_Curve_step(&clamped, &state, 0.0f, 18.0f, 0)) {}
    EXPECT_EQ(state.value, -300.0f);
    EXPECT_TRUE(state.stopped);
    state = state_at(100.0f, 400.0f);
    EXPECT_NEAR(Focal_Curve_restValue(&clamped, &state, 0.0f),
                100.0f + (400.0f - 17.67f) / 2.002f, 1e-3f);
    /* Too slow to move: where it is. */
    state = state_at(100.0f, -17.0f);
    EXPECT_EQ(Focal_Curve_restValue(&decay, &state, 0.0f), 100.0f);

    spring.end_ms = 500.0f;
    state = state_at(320.0f, 0.0f);
    EXPECT_EQ(Focal_Curve_restValue(&spring, &state, 12.0f), 12.0f);
    while (Focal_Curve_step(&spring, &state, 12.0f, 18.0f, 0)) {}
    EXPECT_EQ(state.value, 12.0f);
    state = state_at(320.0f, 0.0f);
    EXPECT_EQ(Focal_Curve_restValue(&timed, &state, 12.0f), 12.0f);
    while (Focal_Curve_step(&timed, &state, 12.0f, 18.0f, 0)) {}
    EXPECT_EQ(state.value, 12.0f);
}

/* ---- Clamp stops -------------------------------------------------------- */

UTEST(curve, spring_clamp_stop_lands_on_the_bound)
{
    struct Focal_Curve curve = Focal_Curve_spring(10.9096f, 1.0f);
    struct Focal_CurveState state = state_at(470.0f, 4000.0f);
    struct reference reference = {470.0 - 300.0, 4000.0};
    double reached = 0.0;
    float used = -1.0f;
    curve.limits = FOCAL_CURVE_CLAMP;
    curve.minimum = 0.0f;
    curve.maximum = 500.0f;
    /* The reference reaches 500 after about 7.8 ms. */
    while (reference.value + 300.0 < 500.0) {
        reference_spring(&reference, 10.9096, 1.0, 0.0, REFERENCE_STEP);
        reached += REFERENCE_STEP * 1000.0;
    }
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 300.0f, 18.0f, &used));
    EXPECT_EQ(state.value, 500.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_NEAR(used, (float)reached, 0.02f);
    EXPECT_NEAR(state.velocity, (float)reference.velocity, 1.0f);
    EXPECT_NEAR(state.elapsed_ms, used, 1e-4f);
    EXPECT_TRUE(used > 0.0f && used < 18.0f);

    /* The next step clears `stopped`; still heading out, it stops at once. */
    used = -1.0f;
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 300.0f, 18.0f, &used));
    EXPECT_TRUE(state.stopped);
    EXPECT_EQ(state.value, 500.0f);
    EXPECT_LT(used, 0.01f);

    /* The lower bound. */
    state = state_at(20.0f, -5000.0f);
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 300.0f, 18.0f, &used));
    EXPECT_EQ(state.value, 0.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_TRUE(state.velocity < -4000.0f);
    EXPECT_TRUE(used > 3.0f && used < 6.0f);

    /* Inside the clamp nothing stops, and used_ms is the whole step. */
    state = state_at(200.0f, 0.0f);
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 300.0f, 18.0f, &used));
    EXPECT_FALSE(state.stopped);
    EXPECT_EQ(used, 18.0f);
}

UTEST(curve, decay_clamp_stop_lands_on_the_bound)
{
    struct Focal_Curve curve = Focal_Curve_decay(2.002f, 17.67f);
    struct Focal_CurveState state = state_at(470.0f, 3000.0f);
    /* Exactly: 1 - exp(-rate t) = rate * 30 / 3000. */
    const double covered = 2.002 * 30.0 / 3000.0;
    const double reached = -log(1.0 - covered) / 2.002 * 1000.0;
    float used = -1.0f;
    curve.limits = FOCAL_CURVE_CLAMP;
    curve.minimum = 0.0f;
    curve.maximum = 500.0f;
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 18.0f, &used));
    EXPECT_EQ(state.value, 500.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_NEAR(used, (float)reached, 1e-3f);
    EXPECT_NEAR(state.velocity, (float)(3000.0 * (1.0 - covered)), 1e-2f);
    EXPECT_NEAR(state.elapsed_ms, used, 1e-4f);

    /* A decay that would rest past the bound stops on the bound instead. */
    state = state_at(495.0f, 30.0f);
    EXPECT_NEAR(Focal_Curve_restValue(&curve, &state, 0.0f), 500.0f, 0.0f);
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 1000.0f, &used));
    EXPECT_EQ(state.value, 500.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_TRUE(state.velocity > 17.67f);
    EXPECT_TRUE(used < 1000.0f);

    state = state_at(200.0f, 3000.0f);
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 18.0f, &used));
    EXPECT_FALSE(state.stopped);
    EXPECT_EQ(used, 18.0f);
}

UTEST(curve, a_value_outside_its_clamp_stops_on_the_bound_at_once)
{
    struct Focal_Curve spring = Focal_Curve_spring(10.9096f, 1.0f);
    struct Focal_Curve decay = Focal_Curve_decay(3.867f, 1.0f);
    struct Focal_CurveState state = state_at(-1.0f, 6.0f);
    float used = -1.0f;
    spring.limits = decay.limits = FOCAL_CURVE_CLAMP;
    spring.minimum = decay.minimum = -0.4f;
    spring.maximum = decay.maximum = 8.4f;
    EXPECT_FALSE(Focal_Curve_step(&decay, &state, 0.0f, 16.0f, &used));
    EXPECT_EQ(state.value, -0.4f);
    EXPECT_EQ(state.velocity, 6.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_EQ(used, 0.0f);
    state = state_at(9.0f, 0.0f);
    EXPECT_FALSE(Focal_Curve_step(&spring, &state, 3.0f, 16.0f, &used));
    EXPECT_EQ(state.value, 8.4f);
    EXPECT_TRUE(state.stopped);
    EXPECT_EQ(used, 0.0f);
}

/* ---- Exact rules for a step --------------------------------------------- */

UTEST(curve_rules, negative_dt_is_zero)
{
    const struct Focal_Curve spring = Focal_Curve_spring(18.2574f, 1.0f);
    const struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    struct Focal_CurveState state = state_at(320.0f, -100.0f);
    float used = -1.0f;
    EXPECT_TRUE(Focal_Curve_step(&spring, &state, 0.0f, -18.0f, &used));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, -100.0f);
    EXPECT_EQ(state.elapsed_ms, 0.0f);
    EXPECT_EQ(used, 0.0f);
    EXPECT_TRUE(Focal_Curve_step(&decay, &state, 0.0f, -18.0f, &used));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, -100.0f);
    EXPECT_TRUE(Focal_Curve_step(&timed, &state, 0.0f, -18.0f, &used));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.elapsed_ms, 0.0f);
}

UTEST(curve_rules, zero_dt_runs_the_rest_tests_only)
{
    struct Focal_Curve spring = Focal_Curve_spring(18.2574f, 1.0f);
    const struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    struct Focal_CurveState state = state_at(320.0f, -100.0f);
    spring.rest_distance = 0.5f;
    spring.rest_velocity = 10.0f;
    spring.limits = FOCAL_CURVE_CLAMP; /* a clamp is not a rest test */
    spring.minimum = 0.0f;
    spring.maximum = 100.0f;

    EXPECT_TRUE(Focal_Curve_step(&spring, &state, 0.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, -100.0f);
    EXPECT_FALSE(state.stopped);
    state = state_at(0.4f, -9.0f);
    EXPECT_FALSE(Focal_Curve_step(&spring, &state, 0.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 0.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    /* The end time is a rest test too. */
    spring.end_ms = 500.0f;
    state = state_at(50.0f, -100.0f);
    state.elapsed_ms = 500.0f;
    EXPECT_FALSE(Focal_Curve_step(&spring, &state, 7.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 7.0f);

    state = state_at(320.0f, 500.0f);
    EXPECT_TRUE(Focal_Curve_step(&decay, &state, 0.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, 500.0f);
    state = state_at(320.0f, -17.0f);
    EXPECT_FALSE(Focal_Curve_step(&decay, &state, 0.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, 0.0f);

    state = state_at(0.0f, 0.0f);
    EXPECT_TRUE(Focal_Curve_step(&timed, &state, 100.0f, 50.0f, 0));
    EXPECT_EQ(state.value, 25.0f);
    state.value = 31.0f; /* a step of no time does not recompute the value */
    EXPECT_TRUE(Focal_Curve_step(&timed, &state, 100.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 31.0f);
    state.elapsed_ms = 200.0f;
    EXPECT_FALSE(Focal_Curve_step(&timed, &state, 100.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 100.0f);
}

UTEST(curve_rules, no_frequency_or_rate_rests_where_it_is)
{
    struct Focal_Curve spring = Focal_Curve_spring(0.0f, 1.0f);
    struct Focal_Curve decay = Focal_Curve_decay(0.0f, 17.67f);
    struct Focal_CurveState state = state_at(320.0f, -100.0f);
    EXPECT_FALSE(Focal_Curve_step(&spring, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    spring.omega = -3.0f;
    state = state_at(320.0f, -100.0f);
    EXPECT_FALSE(Focal_Curve_step(&spring, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 320.0f);
    state = state_at(320.0f, -100.0f);
    EXPECT_FALSE(Focal_Curve_step(&decay, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_EQ(Focal_Curve_restValue(&decay, &state, 0.0f), 320.0f);
    decay.rate = -1.0f;
    state = state_at(320.0f, -100.0f);
    EXPECT_FALSE(Focal_Curve_step(&decay, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 320.0f);
}

UTEST(curve_rules, timed_without_duration_is_on_its_target_after_one_step)
{
    struct Focal_Curve timed = Focal_Curve_timed(0.0f, FOCAL_EASE_OUT_CUBIC);
    struct Focal_CurveState state = state_at(320.0f, 0.0f);
    EXPECT_FALSE(Focal_Curve_step(&timed, &state, 15.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 15.0f);
    timed.duration_ms = -5.0f;
    state = state_at(320.0f, 0.0f);
    EXPECT_FALSE(Focal_Curve_step(&timed, &state, 15.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 15.0f);
}

UTEST(curve_rules, damping_within_a_thousandth_of_one_is_critical)
{
    const struct Focal_Curve critical = Focal_Curve_spring(18.2574f, 1.0f);
    const float dampings[] = {0.9991f, 1.0009f, 0.998f, 1.002f};
    unsigned int i;
    for (i = 0; i < 4; ++i) {
        const struct Focal_Curve curve = bouncing_spring(18.2574f, dampings[i]);
        struct Focal_CurveState expected = state_at(320.0f, -700.0f);
        struct Focal_CurveState state = expected;
        Focal_Curve_step(&critical, &expected, 0.0f, 18.0f, 0);
        Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0);
        if (i < 2) {
            EXPECT_EQ(state.value, expected.value);
            EXPECT_EQ(state.velocity, expected.velocity);
        } else {
            /* Outside the band the other forms run; they differ in the last
             * digits and stay close. */
            EXPECT_NE(state.velocity, expected.velocity);
            EXPECT_NEAR(state.value, expected.value, 0.05f);
        }
    }
}

UTEST(curve_rules, each_constructor_selects_its_forms)
{
    const struct Focal_Curve critical = Focal_Curve_spring(18.2574f, 1.0f);
    const struct Focal_Curve below = Focal_Curve_spring(18.2574f, 0.3f);
    const struct Focal_Curve bounce = bouncing_spring(18.2574f, 0.3f);
    const struct Focal_Curve above = Focal_Curve_spring(18.2574f, 2.0f);
    const struct Focal_Curve above_bounce = bouncing_spring(18.2574f, 2.0f);
    const struct Focal_Curve poles = Focal_Curve_springPoles(6.372f, 96.1008f);
    const struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    const struct Focal_Curve linear = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    const struct Focal_Curve cubic = Focal_Curve_timed(200.0f, FOCAL_EASE_OUT_CUBIC);
    const struct Focal_Curve bezier = Focal_Curve_bezier(200.0f, 0.42f, 0.0f, 0.58f, 1.0f);
    struct Focal_Curve none = critical;
    struct Focal_CurveState expected = state_at(320.0f, -700.0f), state = expected;
    float used = -1.0f;

    /* One step function for the springs without a bounce, one for the
     * spring that bounces, one each for decay, the plain eases and the
     * bezier. */
    EXPECT_TRUE(critical.step != 0);
    EXPECT_TRUE(critical.step == poles.step);
    EXPECT_TRUE(critical.step == above.step);
    EXPECT_TRUE(bounce.step != critical.step);
    EXPECT_TRUE(decay.step != critical.step && decay.step != bounce.step);
    EXPECT_TRUE(linear.step == cubic.step);
    EXPECT_TRUE(bezier.step != linear.step);
    EXPECT_TRUE(linear.step != decay.step && linear.step != critical.step);

    /* The spring without a bounce has no bouncing form: below 1 it steps as
     * critical. */
    Focal_Curve_step(&critical, &expected, 0.0f, 18.0f, 0);
    Focal_Curve_step(&below, &state, 0.0f, 18.0f, 0);
    EXPECT_EQ(state.value, expected.value);
    EXPECT_EQ(state.velocity, expected.velocity);
    state = state_at(320.0f, -700.0f);
    Focal_Curve_step(&bounce, &state, 0.0f, 18.0f, 0);
    EXPECT_NE(state.value, expected.value);
    /* The spring that bounces steps every damping: above 1 as two poles. */
    expected = state = state_at(320.0f, -700.0f);
    Focal_Curve_step(&above, &expected, 0.0f, 18.0f, 0);
    Focal_Curve_step(&above_bounce, &state, 0.0f, 18.0f, 0);
    EXPECT_EQ(state.value, expected.value);
    EXPECT_EQ(state.velocity, expected.velocity);

    /* Focal_Curve_timed takes no bezier: it eases linearly. */
    EXPECT_EQ(Focal_Curve_timed(200.0f, FOCAL_EASE_BEZIER).easing, FOCAL_EASE_LINEAR);
    EXPECT_TRUE(Focal_Curve_timed(200.0f, FOCAL_EASE_BEZIER).step == linear.step);
    EXPECT_EQ(bezier.kind, FOCAL_CURVE_TIMED);
    EXPECT_EQ(bezier.easing, FOCAL_EASE_BEZIER);
    EXPECT_EQ(bezier.duration_ms, 200.0f);
    EXPECT_EQ(bezier.bezier[0], 0.42f);
    EXPECT_EQ(bezier.bezier[1], 0.0f);
    EXPECT_EQ(bezier.bezier[2], 0.58f);
    EXPECT_EQ(bezier.bezier[3], 1.0f);

    /* A curve with no step is at rest. */
    none.step = 0;
    state = state_at(320.0f, -700.0f);
    EXPECT_FALSE(Focal_Curve_step(&none, &state, 0.0f, 18.0f, &used));
    EXPECT_EQ(state.value, 320.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_EQ(used, 18.0f);
}

UTEST(curve_rules, acceleration_limit_runs_to_its_smallest_root)
{
    struct Focal_Curve curve = Focal_Curve_springPoles(6.372f, 96.1008f);
    const struct Focal_Curve free_curve = curve;
    const double w2 = 6.372 * 96.1008, zw2 = 6.372 + 96.1008, limit = 56887.0;
    const double e0 = -2000.0, v0 = 0.0;
    /* (w^2 A / 2) t^2 + (w^2 v + 2 z w A) t + (A + w^2 e + 2 z w v) = 0 */
    const double q2 = 0.5 * w2 * limit, q1 = w2 * v0 + zw2 * limit;
    const double q0 = limit + w2 * e0 + zw2 * v0;
    const double release = (-q1 + sqrt(q1 * q1 - 4.0 * q2 * q0)) / (2.0 * q2);
    struct Focal_CurveState state = state_at((float)e0, (float)v0), expected;
    curve.limits = FOCAL_CURVE_ACCELERATION;
    curve.max_acceleration = (float)limit;
    EXPECT_TRUE(release > 0.1 && release < 0.2); /* about 141 ms */

    /* No root inside the step: constant acceleration for all of it. */
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 16.0f, 0));
    EXPECT_NEAR(state.value, (float)(e0 + 0.5 * limit * 0.016 * 0.016), 1e-3f);
    EXPECT_NEAR(state.velocity, (float)(limit * 0.016), 1e-2f);

    /* A root inside the step: constant acceleration to it, the closed form
     * for what is left. */
    state = state_at((float)e0, (float)v0);
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 200.0f, 0));
    expected = state_at((float)(e0 + 0.5 * limit * release * release), (float)(limit * release));
    Focal_Curve_step(&free_curve, &expected, 0.0f, (float)(200.0 - release * 1000.0), 0);
    EXPECT_NEAR(state.value, expected.value, 0.05f);
    EXPECT_NEAR(state.velocity, expected.velocity, 1.0f);

    /* Within the limit the step is the closed form alone. */
    state = state_at(-60.0f, 0.0f);
    expected = state;
    Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0);
    Focal_Curve_step(&free_curve, &expected, 0.0f, 18.0f, 0);
    EXPECT_EQ(state.value, expected.value);
    EXPECT_EQ(state.velocity, expected.velocity);
}

UTEST(curve_rules, acceleration_limit_is_tested_where_a_step_starts)
{
    struct Focal_Curve curve = Focal_Curve_springPoles(6.372f, 96.1008f);
    const struct Focal_Curve free_curve = curve;
    struct Focal_CurveState state = state_at(-90.0f, 2000.0f), expected;
    curve.limits = FOCAL_CURVE_ACCELERATION;
    curve.max_acceleration = 56887.0f;
    /* The spring wants -149878 here, past the limit: the limit binds. */
    expected = state;
    Focal_Curve_step(&curve, &state, 0.0f, 4.0f, 0);
    EXPECT_NEAR(state.velocity, 2000.0f - 56887.0f * 0.004f, 1e-2f);
    /* One that starts within the limit is not limited later in the step. */
    state = state_at(-90.0f, 0.0f);
    expected = state;
    Focal_Curve_step(&curve, &state, 0.0f, 100.0f, 0);
    Focal_Curve_step(&free_curve, &expected, 0.0f, 100.0f, 0);
    EXPECT_EQ(state.value, expected.value);
}

UTEST(curve_rules, clamp_comes_after_the_acceleration_limit)
{
    struct Focal_Curve curve = Focal_Curve_springPoles(6.372f, 96.1008f);
    struct Focal_CurveState state = state_at(-2000.0f, 0.0f);
    float used = -1.0f;
    curve.limits = FOCAL_CURVE_ACCELERATION | FOCAL_CURVE_CLAMP;
    curve.max_acceleration = 56887.0f;
    curve.minimum = -3000.0f;
    curve.maximum = -1990.0f;
    /* At the limit the 10 px to the bound take sqrt(2 * 10 / 56887) s; the
     * spring alone would cover them in 4 ms. */
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 33.0f, &used));
    EXPECT_EQ(state.value, -1990.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_NEAR(used, 18.750f, 0.01f);
    EXPECT_NEAR(state.velocity, 56887.0f * 0.018750f, 1.0f);
}

UTEST(curve_rules, clamp_comes_before_the_end_time)
{
    struct Focal_Curve curve = Focal_Curve_spring(18.2574f, 1.0f);
    struct Focal_CurveState state = state_at(40.0f, -9000.0f);
    float used = -1.0f;
    curve.limits = FOCAL_CURVE_CLAMP | FOCAL_CURVE_NO_OVERSHOOT;
    curve.minimum = 0.0f;
    curve.maximum = 320.0f;
    curve.end_ms = 10.0f;
    /* The step passes the bound, the end time and the target. */
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 20.0f, 18.0f, &used));
    EXPECT_EQ(state.value, 0.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_TRUE(state.velocity < 0.0f);
    EXPECT_TRUE(used < 10.0f);
}

UTEST(curve_rules, end_time_ends_on_the_target)
{
    struct Focal_Curve curve = Focal_Curve_spring(18.2574f, 1.0f);
    struct Focal_CurveState state = state_at(320.0f, 0.0f);
    float used = -1.0f;
    int i;
    curve.end_ms = 500.0f;
    for (i = 0; i < 4; ++i) EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 100.0f, 0));
    EXPECT_TRUE(state.value > 0.0f);
    /* The step that takes elapsed_ms to end_ms, not only past it. */
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 100.0f, &used));
    EXPECT_EQ(state.value, 0.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_FALSE(state.stopped);
    EXPECT_EQ(used, 100.0f);
    EXPECT_EQ(state.elapsed_ms, 500.0f);
}

UTEST(curve_rules, no_overshoot_rests_when_it_crosses_its_target)
{
    struct Focal_Curve curve = Focal_Curve_spring(18.2574f, 1.0f);
    struct Focal_CurveState state = state_at(30.0f, -6000.0f), free_state = state;
    Focal_Curve_step(&curve, &free_state, 0.0f, 18.0f, 0);
    EXPECT_TRUE(free_state.value < 0.0f); /* without the limit it crosses */
    curve.limits = FOCAL_CURVE_NO_OVERSHOOT;
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 0.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_FALSE(state.stopped);
    /* On its target it is at rest whatever its velocity. */
    state = state_at(0.0f, 500.0f);
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 0.0f);
    /* Short of the target it keeps moving. */
    state = state_at(30.0f, -100.0f);
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0));
    EXPECT_TRUE(state.value > 0.0f);
}

UTEST(curve_rules, spring_rests_within_both_thresholds)
{
    struct Focal_Curve curve = Focal_Curve_spring(10.9096f, 1.0f);
    struct Focal_CurveState state;
    curve.rest_distance = 0.82f;
    curve.rest_velocity = 50.0f;
    state = state_at(0.5f, 80.0f); /* near, still fast */
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 1.0f, 0));
    state = state_at(6.0f, 0.0f);  /* slow, still far */
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 1.0f, 0));
    state = state_at(0.5f, 20.0f);
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 1.0f, 0));
    EXPECT_EQ(state.value, 0.0f);
    EXPECT_EQ(state.velocity, 0.0f);
}

UTEST(curve_rules, spring_rests_by_the_norm)
{
    struct Focal_Curve curve = Focal_Curve_springBounce(0.3f, 0.0f, 0.0f);
    const float w = curve.omega;
    struct Focal_CurveState state;
    curve.limits = FOCAL_CURVE_REST_NORM;
    curve.rest_distance = 0.01f;
    /* sqrt(e^2 + (v / w)^2): 0.006 and 0.006 together are within 0.01. */
    state = state_at(0.006f, 0.006f * w);
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 0.0f, 0));
    EXPECT_EQ(state.value, 0.0f);
    /* 0.008 and 0.008 are not, though each alone is. */
    state = state_at(0.008f, 0.008f * w);
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 0.0f, 0));
    /* rest_velocity plays no part. */
    curve.rest_velocity = 1000.0f;
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 0.0f, 0));
}

UTEST(curve_rules, turned_is_set_when_the_velocity_changes_sign)
{
    const struct Focal_Curve curve = bouncing_spring(25.0f, 0.2f);
    struct Focal_Curve settling = curve;
    const struct Focal_Curve settled = bouncing_spring(25.0f, 0.9f);
    struct Focal_CurveState state = state_at(100.0f, 0.0f), expected;
    settling.settle_damping = 0.9f;

    /* From rest the velocity was zero before the step: not a turn. */
    EXPECT_TRUE(Focal_Curve_step(&settling, &state, 0.0f, 18.0f, 0));
    EXPECT_FALSE(state.turned);
    EXPECT_TRUE(state.velocity < 0.0f);
    /* It first turns after 128 ms. The step that turns runs on `damping`. */
    expected = state;
    EXPECT_TRUE(Focal_Curve_step(&settling, &state, 0.0f, 100.0f, 0));
    EXPECT_FALSE(state.turned);
    Focal_Curve_step(&curve, &expected, 0.0f, 100.0f, 0);
    EXPECT_EQ(state.value, expected.value);
    expected = state;
    EXPECT_TRUE(Focal_Curve_step(&settling, &state, 0.0f, 18.0f, 0));
    EXPECT_TRUE(state.turned);
    EXPECT_TRUE(state.velocity > 0.0f);
    Focal_Curve_step(&curve, &expected, 0.0f, 18.0f, 0);
    EXPECT_EQ(state.value, expected.value);
    /* From the next step settle_damping replaces it. */
    expected = state;
    Focal_Curve_step(&settling, &state, 0.0f, 18.0f, 0);
    Focal_Curve_step(&settled, &expected, 0.0f, 18.0f, 0);
    EXPECT_EQ(state.value, expected.value);
    EXPECT_EQ(state.velocity, expected.velocity);
    /* A settle_damping of 0 keeps `damping`. */
    expected = state;
    Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0);
    expected.turned = 0;
    Focal_Curve_step(&curve, &expected, 0.0f, 18.0f, 0);
    EXPECT_EQ(state.value, expected.value);

    /* Zero counts as a different sign: coming to rest is a turn. */
    settling.limits = FOCAL_CURVE_NO_OVERSHOOT;
    state = state_at(1.0f, -5000.0f);
    EXPECT_FALSE(Focal_Curve_step(&settling, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_TRUE(state.turned);
    /* So is passing the rest test with a velocity, and not without one. */
    settling.limits = 0;
    settling.rest_distance = 0.5f;
    settling.rest_velocity = 10.0f;
    state = state_at(0.1f, -2.0f);
    EXPECT_FALSE(Focal_Curve_step(&settling, &state, 0.0f, 1.0f, 0));
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_TRUE(state.turned);
    state = state_at(0.1f, 0.0f);
    EXPECT_FALSE(Focal_Curve_step(&settling, &state, 0.0f, 0.0f, 0));
    EXPECT_FALSE(state.turned);
}

UTEST(curve_rules, constructors_leave_what_they_do_not_name_at_zero)
{
    const struct Focal_Curve spring = Focal_Curve_spring(18.2574f, 0.7f);
    const struct Focal_Curve bounce = Focal_Curve_springBounce(0.26f, 0.15f, 0.05f);
    const struct Focal_Curve poles = Focal_Curve_springPoles(6.372f, 96.1008f);
    const struct Focal_Curve decay = Focal_Curve_decay(2.002f, 17.67f);
    const struct Focal_Curve timed = Focal_Curve_timed(250.0f, FOCAL_EASE_OUT_CUBIC);
    const struct Focal_Curve bezier = Focal_Curve_bezier(250.0f, 0.25f, 0.1f, 0.25f, 1.0f);
    const struct Focal_Curve *all[] = {&spring, &bounce, &poles, &decay, &timed, &bezier};
    unsigned int i;
    for (i = 0; i < 6; ++i) {
        const struct Focal_Curve *curve = all[i];
        EXPECT_EQ(curve->limits, 0);
        EXPECT_EQ(curve->end_ms, 0.0f);
        EXPECT_EQ(curve->rest_distance, 0.0f);
        EXPECT_EQ(curve->minimum, 0.0f);
        EXPECT_EQ(curve->maximum, 0.0f);
        EXPECT_EQ(curve->max_acceleration, 0.0f);
        if (curve->easing != FOCAL_EASE_BEZIER) {
            EXPECT_EQ(curve->bezier[0], 0.0f);
            EXPECT_EQ(curve->bezier[1], 0.0f);
            EXPECT_EQ(curve->bezier[2], 0.0f);
            EXPECT_EQ(curve->bezier[3], 0.0f);
        }
        if (curve->kind != FOCAL_CURVE_SPRING) {
            EXPECT_EQ(curve->omega, 0.0f);
            EXPECT_EQ(curve->damping, 0.0f);
            EXPECT_EQ(curve->settle_damping, 0.0f);
        }
        if (curve->kind != FOCAL_CURVE_DECAY) {
            EXPECT_EQ(curve->rate, 0.0f);
            EXPECT_EQ(curve->rest_velocity, 0.0f);
        }
        if (curve->kind != FOCAL_CURVE_TIMED) {
            EXPECT_EQ(curve->duration_ms, 0.0f);
            EXPECT_EQ(curve->easing, 0);
        }
    }
    EXPECT_EQ(spring.kind, FOCAL_CURVE_SPRING);
    EXPECT_EQ(spring.omega, 18.2574f);
    EXPECT_EQ(spring.damping, 0.7f);
    EXPECT_EQ(spring.settle_damping, 0.0f);
    EXPECT_NEAR(bounce.omega, 6.2831853f / 0.26f, 1e-4f);
    EXPECT_NEAR(bounce.damping, 0.85f, 1e-6f);
    EXPECT_NEAR(bounce.settle_damping, 0.95f, 1e-6f);
    EXPECT_NEAR(poles.omega, sqrtf(6.372f * 96.1008f), 1e-4f);
    EXPECT_NEAR(poles.damping, (6.372f + 96.1008f) / (2.0f * sqrtf(6.372f * 96.1008f)), 1e-5f);
    EXPECT_EQ(decay.kind, FOCAL_CURVE_DECAY);
    EXPECT_EQ(decay.rate, 2.002f);
    EXPECT_EQ(decay.rest_velocity, 17.67f);
    EXPECT_EQ(timed.kind, FOCAL_CURVE_TIMED);
    EXPECT_EQ(timed.duration_ms, 250.0f);
    EXPECT_EQ(timed.easing, FOCAL_EASE_OUT_CUBIC);
}

UTEST(curve_rules, a_spring_without_thresholds_rests_only_by_end_time_or_no_overshoot)
{
    struct Focal_Curve curve = Focal_Curve_spring(18.2574f, 1.0f);
    struct Focal_CurveState state = state_at(320.0f, 0.0f);
    int i;
    for (i = 0; i < 100; ++i) EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0));
    EXPECT_TRUE(state.value > 0.0f && state.value < 1e-9f);
    curve.end_ms = 1818.0f;
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 18.0f, 0));
    EXPECT_EQ(state.value, 0.0f);

    curve.end_ms = 0.0f;
    curve.limits = FOCAL_CURVE_NO_OVERSHOOT;
    state = state_at(320.0f, -20000.0f);
    EXPECT_TRUE(Focal_Curve_step(&curve, &state, 0.0f, 10.0f, 0));
    EXPECT_FALSE(Focal_Curve_step(&curve, &state, 0.0f, 30.0f, 0));
    EXPECT_EQ(state.value, 0.0f);
}

UTEST(curve_rules, a_timed_curve_is_not_clamped_and_keeps_no_velocity)
{
    struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    struct Focal_Curve bezier = Focal_Curve_bezier(200.0f, 0.42f, 0.0f, 0.58f, 1.0f);
    struct Focal_CurveState state = state_at(0.0f, 0.0f);
    float used = -1.0f;
    timed.limits = bezier.limits = FOCAL_CURVE_CLAMP;
    timed.minimum = bezier.minimum = 10.0f;
    timed.maximum = bezier.maximum = 40.0f;
    /* It starts below its clamp and passes above it. */
    EXPECT_TRUE(Focal_Curve_step(&timed, &state, 100.0f, 100.0f, &used));
    EXPECT_EQ(state.value, 50.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_FALSE(state.stopped);
    EXPECT_EQ(used, 100.0f);
    EXPECT_FALSE(Focal_Curve_step(&timed, &state, 100.0f, 100.0f, &used));
    EXPECT_EQ(state.value, 100.0f);
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_FALSE(state.stopped);
    state = state_at(0.0f, 0.0f);
    EXPECT_TRUE(Focal_Curve_step(&bezier, &state, 100.0f, 100.0f, &used));
    EXPECT_NEAR(state.value, 50.0f, 0.01f);
    EXPECT_EQ(state.velocity, 0.0f);
    EXPECT_FALSE(state.stopped);
}

UTEST(curve_rules, a_step_of_no_time_does_not_apply_the_clamp)
{
    struct Focal_Curve spring = Focal_Curve_spring(10.9096f, 1.0f);
    struct Focal_Curve decay = Focal_Curve_decay(3.867f, 1.0f);
    struct Focal_CurveState state = state_at(9.0f, 6.0f);
    float used = -1.0f;
    spring.limits = decay.limits = FOCAL_CURVE_CLAMP;
    spring.minimum = decay.minimum = -0.4f;
    spring.maximum = decay.maximum = 8.4f;
    EXPECT_TRUE(Focal_Curve_step(&decay, &state, 0.0f, 0.0f, &used));
    EXPECT_EQ(state.value, 9.0f);
    EXPECT_FALSE(state.stopped);
    EXPECT_TRUE(Focal_Curve_step(&spring, &state, 3.0f, 0.0f, &used));
    EXPECT_EQ(state.value, 9.0f);
    EXPECT_FALSE(state.stopped);
    EXPECT_TRUE(Focal_Curve_step(&spring, &state, 3.0f, -5.0f, &used));
    EXPECT_EQ(state.value, 9.0f);
    /* With time it does, before anything moves. */
    EXPECT_FALSE(Focal_Curve_step(&decay, &state, 0.0f, 16.0f, &used));
    EXPECT_EQ(state.value, 8.4f);
    EXPECT_EQ(state.velocity, 6.0f);
    EXPECT_TRUE(state.stopped);
    EXPECT_EQ(used, 0.0f);
}

UTEST(curve_rules, step_end_rules_are_tested_at_a_steps_ends)
{
    /* The exception to "one step equals two halves": a rest snap. Halfway
     * through this step the spring is within both thresholds; by its end it
     * has swung past the velocity threshold again. */
    const struct Focal_Curve free_curve = bouncing_spring(25.0f, 0.05f);
    struct Focal_Curve curve = free_curve;
    struct Focal_CurveState whole = state_at(0.169f, 12.6f), halves = whole, middle = whole;
    curve.rest_distance = 0.6f;
    curve.rest_velocity = 10.0f;
    Focal_Curve_step(&free_curve, &middle, 0.0f, 50.0f, 0);
    EXPECT_TRUE(fabsf(middle.value) < 0.6f && fabsf(middle.velocity) < 10.0f);
    EXPECT_TRUE(Focal_Curve_step(&curve, &whole, 0.0f, 100.0f, 0));
    EXPECT_TRUE(fabsf(whole.velocity) > 10.0f);
    EXPECT_FALSE(Focal_Curve_step(&curve, &halves, 0.0f, 50.0f, 0));
    EXPECT_EQ(halves.value, 0.0f);
    EXPECT_EQ(halves.velocity, 0.0f);
}

UTEST_MAIN()
