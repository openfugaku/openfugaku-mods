/* The transition row of "Who becomes what" (../../MOTION.md): the flights
 * ui/transition.c asks for (Focal_Transition_flight) against the mapping
 * this row promised from the integrator they replaced: the navigation
 * spring, the popover spring, the gesture release with its delay, a bezier
 * presentation, and a tracked finger presented 2 ms behind. The production
 * flight is sampled with each frame's delta; the table holds the promised
 * flight, whose start is the clock the deltas count from, and is stepped at
 * each frame's time. */
#include "focal_animation_table.h"
#include "focal_tracker.h"
#include "focal_transition_sample.h"

#include "against.h"
#include "utest.h"

/* transition.c's pan and push-state calls reach into the toolkit; the motion
 * compared here does not. */
struct Focal_UI;
struct Focal_UI *Focal_current(void);
const struct Focal_PushState *Focal__Navigation_pushStateAt(uint32_t id);
const struct Focal_PushState *Focal__Presentation_pushStateAt(uint32_t id);
struct Focal_UI *Focal_current(void) { return 0; }
const struct Focal_PushState *Focal__Navigation_pushStateAt(uint32_t id) { (void)id; return 0; }
const struct Focal_PushState *Focal__Presentation_pushStateAt(uint32_t id) { (void)id; return 0; }
/* Nor does the owner's step, which reaches the toolkit's table. */
int Focal_animate(uint16_t layer, unsigned int channel, const struct Focal_Flight *flight)
{ (void)layer; (void)channel; (void)flight; return -1; }
int Focal_animationBind(uint16_t layer, unsigned int channel, uint32_t target,
                        enum Focal_AnimatedProperty property, float offset, float scale,
                        float minimum, float maximum)
{
    (void)layer; (void)channel; (void)target; (void)property;
    (void)offset; (void)scale; (void)minimum; (void)maximum;
    return -1;
}
void Focal_animationUnbind(uint16_t layer, unsigned int channel) { (void)layer; (void)channel; }
void Focal_animationRemove(uint16_t layer, unsigned int channel) { (void)layer; (void)channel; }
int Focal_animationStop(uint16_t layer, unsigned int channel, float *value, float *velocity)
{ (void)layer; (void)channel; (void)value; (void)velocity; return 0; }
int Focal_animationValue(uint16_t layer, unsigned int channel, struct Focal_AnimationValue *out)
{ (void)layer; (void)channel; (void)out; return 0; }

#define START_MS 10000.0
#define CLOSED 640.0f
#define OFFSET 1u /* the record's id */

/* The production flight, sampled. */
static struct Focal_TransitionSample production;

/* All three springs stop the moment they cross their target, and never
 * leave 0..closed. */
static struct Focal_Curve transition_spring(float omega, float closed)
{
    struct Focal_Curve curve = Focal_Curve_spring(omega, 1.0f);
    curve.limits = FOCAL_CURVE_NO_OVERSHOOT | FOCAL_CURVE_CLAMP;
    curve.minimum = closed < 0.0f ? closed : 0.0f;
    curve.maximum = closed < 0.0f ? 0.0f : closed;
    return curve;
}

/* The flight a new target starts: from the offset shown, with no velocity,
 * at `now`. */
static int fly(struct against_tables *tables, const struct Focal_Curve *curve,
               struct Focal_Transition *transition, float delay_ms, double now)
{
    Focal_TransitionSample_begin(&production, transition, 1);
    struct Focal_Flight flight = against_flight_from(curve, transition->target, now,
                                                     transition->offset, 0.0f);
    flight.delay_ms = delay_ms;
    return against_fly(tables, OFFSET, &flight);
}

/* Advance both through the same frames from `*now` until both rest. */
static struct against run(const char *name, struct Focal_Transition *transition,
                          struct against_tables *tables, double *now, const float *frames,
                          unsigned int frame_count)
{
    struct against result = against_begin(name);
    const double began = *now;
    unsigned int frame = 0;
    int old_moving = 1, new_moving = 1;
    while (!against_done(&result) && frame < 2000) {
        const float delta = frames[frame % frame_count];
        *now += (double)delta;
        ++frame;
        if (old_moving) old_moving = Focal_TransitionSample_advance(&production, transition, delta);
        if (new_moving) new_moving = against_step(tables, *now);
        against_frame(&result, *now - began, transition->offset, against_shown(tables, 0),
                      old_moving, new_moving);
    }
    against_report(&result, "px");
    return result;
}

static const float STEADY[] = {18.0f};
static const float UNEVEN[] = {18.0f, 17.0f, 36.0f, 18.5f, 54.0f, 16.0f};

UTEST(against_transition, navigation)
{
    struct Focal_Curve curve = transition_spring(18.2574f, CLOSED);
    unsigned int i;
    curve.end_ms = 500.0f;
    for (i = 0; i < 4; ++i) {
        const int open = !(i & 1);
        struct Focal_Transition transition = {0};
        struct against_tables tables;
        struct against result;
        double now = START_MS;
        /* The first target places it; the second starts the motion. */
        Focal_Transition_setNavigationTarget(&transition, !open, CLOSED);
        ASSERT_TRUE(Focal_Transition_setNavigationTarget(&transition, open, CLOSED));
        against_tables_begin(&tables);
        ASSERT_EQ(fly(&tables, &curve, &transition, 0.0f, now), 0);
        result = run(open ? "navigation push" : "navigation pop", &transition, &tables, &now,
                     i < 2 ? STEADY : UNEVEN, i < 2 ? 1 : 6);
        EXPECT_LT(result.largest, 0.5);
        EXPECT_LE(fabs(against_rest_difference(&result)), 18.0);
    }
}

UTEST(against_transition, navigation_reversed_in_flight)
{
    struct Focal_Curve curve = transition_spring(18.2574f, CLOSED);
    struct Focal_Transition transition = {0};
    struct against_tables tables;
    struct against result;
    double now = START_MS;
    int i;
    curve.end_ms = 500.0f;
    Focal_Transition_setNavigationTarget(&transition, 0, CLOSED);
    Focal_Transition_setNavigationTarget(&transition, 1, CLOSED);
    against_tables_begin(&tables);
    ASSERT_EQ(fly(&tables, &curve, &transition, 0.0f, now), 0);
    for (i = 0; i < 6; ++i) {
        now += 18.0;
        Focal_TransitionSample_advance(&production, &transition, 18.0f);
        ASSERT_TRUE(against_step(&tables, now));
    }
    EXPECT_NEAR(transition.offset, against_shown(&tables, 0), 0.01f);
    /* A new target restarts the motion from where it is, with no velocity:
     * a new flight for the moving record, with the velocity set. */
    ASSERT_TRUE(Focal_Transition_setNavigationTarget(&transition, 0, CLOSED));
    Focal_TransitionSample_begin(&production, &transition, 0);
    {
        struct Focal_Flight flight = against_flight(&curve, transition.target, now);
        flight.flags = FOCAL_FLIGHT_SET_VELOCITY;
        ASSERT_EQ(against_fly(&tables, OFFSET, &flight), 0);
    }
    result = run("navigation push reversed after 6 frames", &transition, &tables, &now, STEADY, 1);
    EXPECT_LT(result.largest, 0.5);
    EXPECT_LE(fabs(against_rest_difference(&result)), 18.0);
}

UTEST(against_transition, popover)
{
    const unsigned int durations[] = {200u, 350u, 120u};
    unsigned int i;
    for (i = 0; i < 6; ++i) {
        const unsigned int duration = durations[i % 3];
        const int open = i < 3;
        const float closed = i == 5 ? -CLOSED : CLOSED;
        struct Focal_Curve curve = transition_spring(10000.0f / (float)duration, closed);
        struct Focal_Transition transition = {0};
        struct against_tables tables;
        struct against result;
        double now = START_MS;
        curve.rest_distance = 0.5f;
        curve.rest_velocity = 10.0f;
        Focal_Transition_setTarget(&transition, !open, closed, duration);
        ASSERT_TRUE(Focal_Transition_setTarget(&transition, open, closed, duration));
        against_tables_begin(&tables);
        ASSERT_EQ(fly(&tables, &curve, &transition, 0.0f, now), 0);
        result = run(open ? "popover open" : "popover close", &transition, &tables, &now,
                     i == 1 ? UNEVEN : STEADY, i == 1 ? 6 : 1);
        EXPECT_LT(result.largest, 0.5);
        EXPECT_LE(fabs(against_rest_difference(&result)), 18.0);
    }
}

UTEST(against_transition, gesture_release)
{
    /* The finger's offset, its velocity in px/s, and whether it closes. */
    const struct { float offset, velocity; int closes; } releases[] = {
        {200.0f, 300.0f, 1},    /* slow: the full 350 ms */
        {200.0f, 4000.0f, 1},   /* fast: 110 ms */
        {420.0f, -2500.0f, 0},  /* thrown back open: 168 ms */
        {60.0f, 0.0f, 0},       /* let go: back open in 350 ms */
        {600.0f, 9000.0f, 1},   /* nearly closed and fast: 4.4 ms */
    };
    unsigned int i;
    for (i = 0; i < 5; ++i) {
        struct Focal_Transition transition = {0};
        struct against_tables tables;
        struct Focal_Curve curve;
        struct against result;
        double now = START_MS;
        Focal_Transition_setNavigationTarget(&transition, 1, CLOSED);
        Focal_Transition_drag(&transition, releases[i].offset, releases[i].velocity, 3000000u,
                              START_MS - 10.0);
        Focal_Transition_present(&transition, START_MS);
        ASSERT_EQ(transition.offset, releases[i].offset);
        Focal_Transition_release(&transition, !releases[i].closes, releases[i].velocity, START_MS);
        /* The release picks its duration from the distance and the speed;
         * the spring's frequency and end time follow from it. It starts at
         * the gesture's time, 0.91 ms later. */
        curve = transition_spring(9.2334f / (transition.duration_ms * 0.001f), CLOSED);
        curve.end_ms = transition.duration_ms;
        against_tables_begin(&tables);
        ASSERT_EQ(fly(&tables, &curve, &transition, 0.91f, now), 0);
        ASSERT_EQ(tables.presented.records[0].phase, FOCAL_ANIMATION_WAITING);
        ASSERT_EQ(tables.presented.records[0].zero_ms, START_MS + (double)0.91f);
        printf("    release at %.0f px, %.0f px/s: %.1f ms\n", (double)releases[i].offset,
               (double)releases[i].velocity, (double)transition.duration_ms);
        result = run(releases[i].closes ? "gesture release, closing" : "gesture release, returning",
                     &transition, &tables, &now, i == 1 ? UNEVEN : STEADY, i == 1 ? 6 : 1);
        EXPECT_LT(result.largest, 0.5);
        EXPECT_LE(fabs(against_rest_difference(&result)), 18.0);
    }
}

UTEST(against_transition, bezier_presentation)
{
    const float curves[][4] = {{0.25f, 0.1f, 0.25f, 1.0f}, {0.42f, 0.0f, 0.58f, 1.0f},
                               {0.2f, 0.9f, 0.3f, 1.0f}};
    unsigned int i;
    for (i = 0; i < 3; ++i) {
        const struct Focal_Curve curve = Focal_Curve_bezier(300.0f, curves[i][0], curves[i][1],
                                                            curves[i][2], curves[i][3]);
        struct Focal_Transition transition = {0};
        struct against_tables tables;
        struct against result;
        double now = START_MS;
        Focal_Transition_setBezierTarget(&transition, 0, CLOSED, 300u, curves[i][0], curves[i][1],
                                         curves[i][2], curves[i][3]);
        ASSERT_TRUE(Focal_Transition_setBezierTarget(&transition, 1, CLOSED, 300u, curves[i][0],
                                                     curves[i][1], curves[i][2], curves[i][3]));
        against_tables_begin(&tables);
        ASSERT_EQ(fly(&tables, &curve, &transition, 0.0f, now), 0);
        result = run("bezier presentation", &transition, &tables, &now, i == 2 ? UNEVEN : STEADY,
                     i == 2 ? 6 : 1);
        EXPECT_LT(result.largest, 0.01);
        EXPECT_EQ(against_rest_difference(&result), 0.0);
    }
}

UTEST(against_transition, tracked_finger_presented_two_ms_behind)
{
    /* Reports every 4 to 9 ms, a burst of ten inside one frame, and a pause;
     * frames every 18 ms from 10000. While dragged the owner sets the layers
     * itself, from the tracker; no record moves. */
    const double gaps[] = {8.0, 7.5, 9.0, 4.0, 8.2, 0.3, 0.3, 0.3, 0.3, 0.3, 0.3, 0.3, 0.3, 0.3,
                           0.3, 8.0, 8.5, 17.9, 0.2, 8.0, 40.0, 8.0, 7.0};
    const unsigned int report_count = sizeof gaps / sizeof gaps[0];
    struct against result = against_begin("tracked finger, presented 2 ms behind");
    struct Focal_Transition transition = {0};
    struct Focal_Tracker tracker;
    double now = START_MS, delivered = START_MS - 3.0;
    unsigned int next = 0, frame, applied = 0;
    float finger = 6.0f, shown, value;
    Focal_Transition_setNavigationTarget(&transition, 1, CLOSED);
    shown = transition.offset;
    Focal_Tracker_begin(&tracker);
    for (frame = 0; frame < 16; ++frame) {
        now += 18.0;
        while (next < report_count && delivered + gaps[next] <= now) {
            delivered += gaps[next];
            finger += 11.0f + (float)(next % 3u);
            Focal_Transition_drag(&transition, finger, 900.0f, 3000u * (next + 1u), delivered);
            Focal_Tracker_add(&tracker, finger, 3000u * (next + 1u), delivered, 3000000.0f, 0.25f);
            ++next;
        }
        Focal_Transition_present(&transition, now);
        /* Before a report qualifies the owner keeps showing what it shows. */
        if (Focal_Tracker_presented(&tracker, now, 2.0f, &value)) {
            shown = value;
            ++applied;
        }
        against_frame(&result, now - START_MS, transition.offset, shown, 1, 1);
        /* The transition's own tracker has more to show exactly when this one does. */
        EXPECT_EQ(Focal_Tracker_pending(&tracker),
                  Focal_Tracker_pending(&transition.presented));
    }
    ASSERT_EQ(next, report_count);
    EXPECT_TRUE(applied > 8);
    /* The lift samples what the handoff snapshot shows: 4 ms earlier. */
    Focal_Transition_finishTracking(&transition, now + 5.0);
    if (Focal_Tracker_presented(&tracker, now + 5.0 - 4.0, 2.0f, &value)) shown = value;
    against_frame(&result, now + 5.0 - START_MS, transition.offset, shown, 0, 0);
    against_report(&result, "px");
    EXPECT_EQ(result.largest, 0.0);
}

UTEST_MAIN()
