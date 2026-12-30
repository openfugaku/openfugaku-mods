/* Host checks for Fluid Kit's springs and motion values.
 *
 * Ported from the pinned Fluid Kit source at
 * third_party/fluid-kit/packages/core/src/springAnimator.ts and motion.ts
 * (MIT, Copyright (c) 2026 Mikhail Mogilnikov). A motion's channels are
 * animations on Focal's table, so the checks run in a toolkit
 * (motion_host.h): the closed form upstream's `step` evaluates is the
 * reference for a channel's flight, and the animator checks cover its
 * interruptible behavior, its rest and its frame clock.
 */
#include "Motion.h"
#include "../core/FluidMath.h"
#include "motion_host.h"

#include <math.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

static int near(float actual, float expected, float tolerance)
{
    float difference = actual - expected;
    if (difference < 0.0f) difference = -difference;
    return difference <= tolerance;
}

static void expect_near(float actual, float expected, float tolerance)
{
    CHECK(near(actual, expected, tolerance));
}

UTEST(fluid_spring, freestanding_arc_tangent_matches_host_over_contour_range)
{
    for (int i = -4096; i <= 4096; ++i) {
        const float angle = (float)i / 160.0f;
        const float sine = sinf(angle), cosine = cosf(angle);
        ASSERT_LT(fabsf(fluid_atan2(sine, cosine) - atan2f(sine, cosine)), 5e-7f);
    }
}

static struct Focal_FluidSpringSet one(struct Focal_FluidSpring spring)
{
    struct Focal_FluidSpringSet set = {0};
    set.shared = spring;
    return set;
}

/* Present the frame for `now_ms` and read the motion as that frame shows
 * it. */
static int frame(struct Focal_FluidMotion *motion, double now_ms)
{
    host_frame(now_ms);
    return Focal_FluidMotion_follow(motion, now_ms);
}

/* Reference: the closed form in springAnimator.ts, in double precision and
 * with the same branch for a critically damped spring. */
static double reference_step(double x, double v, double goal, double omega,
                             double zeta, double dt, double *out_velocity)
{
    const double e = x - goal;
    const double decay = exp(-zeta * omega * dt);
    if (zeta >= 1) {
        const double b = v + omega * e;
        *out_velocity = (v - omega * b * dt) * decay;
        return goal + (e + b * dt) * decay;
    }
    {
        const double wd = omega * sqrt(1 - zeta * zeta);
        const double c = cos(wd * dt), s = sin(wd * dt);
        *out_velocity = decay * (v * c -
            ((zeta * omega * v + omega * omega * e) / wd) * s);
        return goal + decay * (e * c + ((v + zeta * omega * e) / wd) * s);
    }
}

UTEST(fluid_spring, presets_and_tuning)
{
    check_result = utest_result;
    struct Focal_FluidSpring smooth = Focal_FluidSpring_named(
        FOCAL_FLUID_SPRING_SMOOTH);
    struct Focal_FluidSpring snappy = Focal_FluidSpring_named(
        FOCAL_FLUID_SPRING_SNAPPY);
    struct Focal_FluidSpring tuned;

    expect_near(smooth.duration, 0.30f, 1e-6f);
    expect_near(smooth.bounce, 0.0f, 1e-6f);
    expect_near(snappy.duration, 0.26f, 1e-6f);
    expect_near(snappy.bounce, 0.15f, 1e-6f);

    /* A duration of zero keeps the preset's pace; extra bounce is clamped. */
    tuned = Focal_FluidSpring_tuned(FOCAL_FLUID_SPRING_SNAPPY, 0, 0.5f);
    expect_near(tuned.duration, 0.26f, 1e-6f);
    expect_near(tuned.bounce, 0.65f, 1e-6f);
    tuned = Focal_FluidSpring_tuned(FOCAL_FLUID_SPRING_SNAPPY, 0.8f, -1.0f);
    expect_near(tuned.duration, 0.8f, 1e-6f);
    expect_near(tuned.bounce, 0.0f, 1e-6f);
    tuned = Focal_FluidSpring_tuned(FOCAL_FLUID_SPRING_SMOOTH, 0, 2.0f);
    expect_near(tuned.bounce, 0.99f, 1e-6f);
    expect_near(tuned.settle, 0.99f, 1e-6f);
}

MOTION_UTEST(fluid_spring, a_flight_follows_the_closed_form)
{
    check_result = utest_result;
    const float damping[] = {0.37f, 0.85f, 1.0f};
    const double omega = 20.0;
    unsigned int j, step;

    for (j = 0; j < sizeof damping / sizeof damping[0]; ++j) {
        const struct Focal_FluidSpringSet springs = one((struct Focal_FluidSpring){
            (float)(6.283185307179586 / omega), 1.0f - damping[j], 1.0f - damping[j]});
        struct Focal_FluidMotion motion = {0};
        const float start = 0.0f, goal = 1.0f;
        const double base = 1000.0 * (j + 1);
        double x = 0.0, v = 0.0;
        Focal_FluidMotion_attach(&motion, host_layer(), 0, 1);
        CHECK(Focal_FluidMotion_init(&motion, &start, 1, &springs, 1e-6f, 0, 0) == 0);
        /* A push toward the goal: the flight starts with it. */
        Focal_FluidMotion_setVelocity(&motion, 0, 30.0f);
        v = 30.0;
        Focal_FluidMotion_to(&motion, &goal, 0, base);
        for (step = 1; step <= 12; ++step) {
            x = reference_step(x, v, 1.0, omega, damping[j], 0.016, &v);
            CHECK(frame(&motion, base + 16.0 * step));
            expect_near(motion.channels[0].position, (float)x, 1e-3f);
            expect_near(motion.channels[0].velocity, (float)v, 2e-2f);
        }
        Focal_FluidMotion_release(&motion);
    }
}

static unsigned int rests;
static void count_rest(void *context)
{
    (void)context;
    ++rests;
}

MOTION_UTEST(fluid_spring, channels_rest_together_and_report_once)
{
    check_result = utest_result;
    struct Focal_FluidSpringSet springs = one(
        Focal_FluidSpring_named(FOCAL_FLUID_SPRING_BOUNCY));
    struct Focal_FluidMotion motion = {0};
    const float initial[] = {0, 0, 7};
    const float target[] = {4, 300, 7};
    int step, rested = -1;

    rests = 0;
    Focal_FluidMotion_attach(&motion, host_layer(), 0, 1);
    Focal_FluidMotion_init(&motion, initial, 3, &springs, 0.01f, count_rest, 0);
    Focal_FluidMotion_to(&motion, target, 0, 0);
    /* A channel already on its target takes no animation. */
    CHECK(motion.channels[0].flying && motion.channels[1].flying);
    CHECK(!motion.channels[2].flying);
    for (step = 1; step <= 400; ++step) {
        const int moving = frame(&motion, 16.0 * step);
        /* The short channel waits for the long one: neither snaps alone. */
        if (moving) CHECK(motion.channels[0].flying && motion.channels[1].flying);
        if (!moving) {
            rested = step;
            break;
        }
    }
    CHECK(rested > 0);
    CHECK(rests == 1);
    CHECK(!motion.moving);
    expect_near(motion.channels[0].position, 4.0f, 0.0f);
    expect_near(motion.channels[1].position, 300.0f, 0.0f);
    expect_near(motion.channels[1].velocity, 0.0f, 0.0f);
    /* Its animations are given up: the table holds nothing of it. */
    host_frame(16.0 * (rested + 1));
    {
        int moving;
        (void)Focal_animationCommit(host_ui, &moving);
        CHECK(!moving);
    }
    CHECK(!Focal_FluidMotion_follow(&motion, 16.0 * (rested + 2)));
    CHECK(rests == 1);
}

UTEST(fluid_spring, transitions_have_upstream_defaults)
{
    check_result = utest_result;
    struct Focal_FluidTransition opacity = Focal_FluidTransition_opacity();
    struct Focal_FluidTransition scale = Focal_FluidTransition_scale(
        FOCAL_FLUID_TRANSITION_DEFAULT_SCALE);
    struct Focal_FluidTransition blur = Focal_FluidTransition_blurReplace(
        FOCAL_FLUID_TRANSITION_DEFAULT_BLUR,
        FOCAL_FLUID_TRANSITION_DEFAULT_BLUR_SCALE);
    struct Focal_FluidTransition move = Focal_FluidTransition_move(
        0, FOCAL_FLUID_TRANSITION_DEFAULT_MOVE_Y);

    CHECK(opacity.has_opacity && !opacity.has_scale && !opacity.has_blur);
    CHECK(scale.has_opacity && scale.has_scale);
    expect_near(scale.scale, 0.96f, 1e-6f);
    CHECK(blur.has_blur);
    expect_near(blur.blur, 8.0f, 1e-6f);
    expect_near(blur.scale, 0.9f, 1e-6f);
    CHECK(move.has_x && move.has_y);
    expect_near(move.y, 12.0f, 1e-6f);
}

MOTION_UTEST(fluid_spring, animator_retargets_and_jumps)
{
    check_result = utest_result;
    struct Focal_FluidSpringSet springs = one(
        Focal_FluidSpring_named(FOCAL_FLUID_SPRING_SNAPPY));
    struct Focal_FluidMotion motion = {0};
    const float initial[] = {0, 0};
    const float target[] = {100, 200};
    const float other[] = {50, 50};
    float values[2], before;
    int step;

    Focal_FluidMotion_attach(&motion, host_layer(), 0, 1);
    CHECK(Focal_FluidMotion_init(&motion, initial, 2, &springs, 0.01f, 0, 0) == 0);
    Focal_FluidMotion_values(&motion, values, 2);
    expect_near(values[0], 0.0f, 1e-6f);
    Focal_FluidMotion_to(&motion, target, 0, 0);
    for (step = 0; step < 400; ++step)
        if (!frame(&motion, (double)(step + 1) * (1000.0 / 60.0)))
            break;
    Focal_FluidMotion_values(&motion, values, 2);
    expect_near(values[0], 100.0f, 1e-5f);
    expect_near(values[1], 200.0f, 1e-5f);

    /* Retargeting keeps the flight: the value and speed it has go on to
     * the new goal. */
    Focal_FluidMotion_to(&motion, initial, 0, 7000.0);
    for (step = 0; step < 3; ++step)
        frame(&motion, (double)(step + 1) * (1000.0 / 60.0) + 7000.0);
    before = motion.channels[0].position;
    CHECK(before < 100.0f && before > 50.0f);
    CHECK(motion.channels[0].velocity < 0.0f);
    Focal_FluidMotion_retarget(&motion, other, 7050.0);
    CHECK(frame(&motion, 7050.0 + 1000.0 / 60.0));
    CHECK(motion.channels[0].position < before);
    CHECK(motion.channels[0].goal == 50.0f);

    /* Jumping keeps the goal, and the flight goes on from there. */
    Focal_FluidMotion_jump(&motion, target, 0, 0);
    Focal_FluidMotion_values(&motion, values, 2);
    expect_near(values[0], 100.0f, 1e-5f);
    expect_near(values[1], 200.0f, 1e-5f);
    CHECK(motion.channels[0].goal == 50.0f);
    /* The frame that hears of the jump shows it there; the next has moved. */
    CHECK(frame(&motion, 7050.0 + 2000.0 / 60.0));
    expect_near(motion.channels[0].position, 100.0f, 1e-5f);
    CHECK(frame(&motion, 7050.0 + 3000.0 / 60.0));
    CHECK(motion.channels[0].position < 100.0f && motion.channels[0].position > 50.0f);
    for (step = 4; step < 400; ++step)
        if (!frame(&motion, (double)step * (1000.0 / 60.0) + 7050.0))
            break;
    expect_near(motion.channels[0].position, 50.0f, 1e-5f);
    expect_near(motion.channels[1].position, 50.0f, 1e-5f);

    /* Stopped, it stays where it was last read. */
    Focal_FluidMotion_to(&motion, target, 0, 20000.0);
    frame(&motion, 20016.0);
    frame(&motion, 20032.0);
    before = motion.channels[0].position;
    Focal_FluidMotion_stop(&motion);
    CHECK(!frame(&motion, 20048.0));
    expect_near(motion.channels[0].position, before, 0.0f);
}

MOTION_UTEST(fluid_spring, animator_clamps_a_late_frame)
{
    check_result = utest_result;
    struct Focal_FluidSpringSet springs = one(
        Focal_FluidSpring_named(FOCAL_FLUID_SPRING_SMOOTH));
    struct Focal_FluidMotion motion = {0};
    const float initial[] = {0};
    const float target[] = {100};
    float on_time[1], late[1];

    /* A frame a second late steps a thirtieth of a second. */
    Focal_FluidMotion_attach(&motion, host_layer(), 0, 1);
    Focal_FluidMotion_init(&motion, initial, 1, &springs, 0.001f, 0, 0);
    Focal_FluidMotion_to(&motion, target, 0, 1000.0);
    frame(&motion, 1000.0);
    frame(&motion, 2000.0);
    Focal_FluidMotion_values(&motion, late, 1);
    Focal_FluidMotion_init(&motion, initial, 1, &springs, 0.001f, 0, 0);
    Focal_FluidMotion_to(&motion, target, 0, 5000.0);
    frame(&motion, 5000.0);
    frame(&motion, 5000.0 + 1000.0 / 30.0);
    Focal_FluidMotion_values(&motion, on_time, 1);
    CHECK(on_time[0] > 0.0f && on_time[0] < 100.0f);
    expect_near(late[0], on_time[0], 2e-3f);
}

MOTION_UTEST(fluid_spring, clock_rate_scales_the_late_frame_cap)
{
    check_result = utest_result;
    struct Focal_FluidSpringSet springs = one(
        Focal_FluidSpring_named(FOCAL_FLUID_SPRING_SMOOTH));
    struct Focal_FluidMotion motion = {0};
    const float initial[] = {0};
    const float target[] = {100};
    float slowed, reference;

    /* On a logical clock at a tenth of real time, a frame 150 logical ms
     * late steps a tenth of a thirtieth of a second. */
    Focal_FluidMotion_attach(&motion, host_layer(), 0, 1);
    Focal_FluidMotion_setClockRate(0.1f);
    Focal_FluidMotion_init(&motion, initial, 1, &springs, 0.001f, 0, 0);
    Focal_FluidMotion_to(&motion, target, 0, 1000.0);
    frame(&motion, 1000.0);
    frame(&motion, 1150.0);
    slowed = motion.channels[0].position;
    Focal_FluidMotion_setClockRate(1.0f);
    Focal_FluidMotion_init(&motion, initial, 1, &springs, 0.001f, 0, 0);
    Focal_FluidMotion_to(&motion, target, 0, 5000.0);
    frame(&motion, 5000.0);
    frame(&motion, 5000.0 + 100.0 / 30.0);
    reference = motion.channels[0].position;
    CHECK(reference > 0.0f && reference < 100.0f);
    expect_near(slowed, reference, 2e-3f);
}

MOTION_UTEST(fluid_spring, time_scale_stretches_the_spring)
{
    check_result = utest_result;
    struct Focal_FluidSpringSet springs = one(
        Focal_FluidSpring_named(FOCAL_FLUID_SPRING_BOUNCY));
    struct Focal_FluidMotion motion = {0};
    const float initial[] = {0};
    const float target[] = {100};
    float full[2], half[2];
    int step;

    Focal_FluidMotion_attach(&motion, host_layer(), 0, 1);
    Focal_FluidMotion_init(&motion, initial, 1, &springs, 0.001f, 0, 0);
    Focal_FluidMotion_to(&motion, target, 0, 1000.0);
    for (step = 1; step <= 4; ++step) frame(&motion, 1000.0 + 8.0 * step);
    full[0] = motion.channels[0].position;
    full[1] = motion.channels[0].velocity;

    /* At half speed the same pose takes twice as long, and the velocity read
     * is still per second of the motion's own time. */
    Focal_FluidMotion_setTimeScale(0.5f);
    Focal_FluidMotion_init(&motion, initial, 1, &springs, 0.001f, 0, 0);
    Focal_FluidMotion_to(&motion, target, 0, 5000.0);
    for (step = 1; step <= 4; ++step) frame(&motion, 5000.0 + 16.0 * step);
    half[0] = motion.channels[0].position;
    half[1] = motion.channels[0].velocity;
    Focal_FluidMotion_setTimeScale(1.0f);
    CHECK(full[0] > 0.0f && full[0] < 100.0f);
    expect_near(half[0], full[0], 2e-3f);
    expect_near(half[1], full[1], 0.5f);
}

UTEST_MAIN()
