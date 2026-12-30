/* Host checks for the animation table (../../MOTION.md, "The animation
 * table" and the check entry "The table"). A harness holds a model table, a
 * presented table and a clock, and plays both sides: the UI side requests
 * and commits, the draw steps, and what `apply` and `released` are given is
 * recorded. Where a record should move as its curve does, the expectation is
 * Focal_Curve_step called with the same steps, compared exactly. */
#include "focal_animation_table.h"

#include "utest.h"
#include <string.h>

#define FRAME 18.33
#define START_MS 5000.0

/* ---- The harness ---------------------------------------------------------- */

struct write {
    uint32_t layer;
    uint8_t property;
    float value;
};

/* The storage the harness gives each table. */
#define RECORDS 32
#define BINDINGS 64
struct storage {
    struct Focal_AnimationRecord records[RECORDS];
    struct Focal_AnimationBinding bindings[BINDINGS];
};
static struct storage model_storage, presented_storage;

static struct {
    struct Focal_AnimationTable model, presented;
    double now;                      /* the draw's clock */
    struct Focal_AnimationStep step; /* what the last step returned */
    uint32_t finished, watched;      /* what the last commit collected */
    struct write writes[128];        /* what the last step gave `apply` */
    unsigned int write_count;
    uint32_t released[32];           /* what the last commit gave `released` */
    unsigned int released_count;
} h;

static void begin(void)
{
    memset(&h, 0, sizeof h);
    memset(&model_storage, 0, sizeof model_storage);
    memset(&presented_storage, 0, sizeof presented_storage);
    (void)Focal_AnimationTable_move(&h.model, model_storage.records, RECORDS,
                                    model_storage.bindings, BINDINGS);
    (void)Focal_AnimationTable_move(&h.presented, presented_storage.records, RECORDS,
                                    presented_storage.bindings, BINDINGS);
    h.now = START_MS;
}

/* A bit per slot whose record carries `mark`. */
static uint32_t marked(const struct Focal_AnimationTable *table, uint8_t mark)
{
    uint32_t slots = 0;
    for (unsigned int slot = 0; slot < table->capacity; ++slot)
        if (table->records[slot].marks & mark) slots |= (uint32_t)1 << slot;
    return slots;
}

static void record_apply(void *context, uint32_t layer, uint8_t property, float value)
{
    struct write *write = &h.writes[h.write_count++ % 128u];
    (void)context;
    write->layer = layer;
    write->property = property;
    write->value = value;
}

static void record_released(void *context, uint32_t layer)
{
    (void)context;
    h.released[h.released_count++ % 32u] = layer;
}

/* The UI side's commit. */
static void commit(void)
{
    h.released_count = 0;
    (void)Focal_AnimationTable_commit(&h.presented, &h.model, record_released, &h);
    h.finished = marked(&h.model, FOCAL_RECORD_FINISHED);
    h.watched = marked(&h.model, FOCAL_RECORD_WATCHED);
}

/* The draw: a frame presented at `now`. */
static void draw_at(double now)
{
    h.now = now;
    h.write_count = 0;
    h.step = Focal_AnimationTable_step(&h.presented, now, record_apply, &h);
}

/* The next frame. */
static void draw(void)
{
    draw_at(h.now + FRAME);
}

static const struct Focal_AnimationRecord *shown(int slot)
{
    return &h.presented.records[slot];
}

static const struct Focal_AnimationRecord *wanted(int slot)
{
    return &h.model.records[slot];
}

/* A flight on `curve` toward `target` from where the record is, whose time
 * zero is now. */
static struct Focal_Flight flight_to(struct Focal_Curve curve, float target)
{
    struct Focal_Flight flight;
    memset(&flight, 0, sizeof flight);
    flight.curve = curve;
    flight.target = target;
    flight.start_ms = h.now;
    return flight;
}

/* The same from `value` with `velocity`: a record's first flight. */
static struct Focal_Flight flight_from(struct Focal_Curve curve, float value, float velocity,
                                       float target)
{
    struct Focal_Flight flight = flight_to(curve, target);
    flight.flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_SET_VELOCITY;
    flight.value = value;
    flight.velocity = velocity;
    return flight;
}

static int fly(uint32_t id, struct Focal_Flight flight)
{
    return Focal_AnimationTable_fly(&h.model, id, &flight);
}

/* The UI side stops a record a little after the last frame was drawn. */
#define STOP_AFTER_MS 3.0

static int stop(uint32_t id, float *value, float *velocity)
{
    return Focal_AnimationTable_stop(&h.presented, &h.model, id, h.now + STOP_AFTER_MS, value,
                                     velocity);
}

/* A binding with no clamp. */
static struct Focal_AnimationBinding binding(uint32_t layer, uint8_t property, float offset,
                                             float scale)
{
    struct Focal_AnimationBinding result;
    memset(&result, 0, sizeof result);
    result.layer_id = layer;
    result.property = property;
    result.offset = offset;
    result.scale = scale;
    result.minimum = 1.0f;
    result.maximum = 0.0f;
    return result;
}

static int bind(uint32_t id, struct Focal_AnimationBinding wanted_binding)
{
    return Focal_AnimationTable_bind(&h.model, id, &wanted_binding);
}

/* The write the last step made to a layer's property, or null. */
static const struct write *written(uint32_t layer, uint8_t property)
{
    unsigned int i;
    for (i = 0; i < h.write_count && i < 128u; ++i)
        if (h.writes[i].layer == layer && h.writes[i].property == property) return &h.writes[i];
    return 0;
}

/* The curve alone, given the steps a record should take. */
struct reference {
    struct Focal_Curve curve;
    struct Focal_CurveState state;
    float target, cap_ms;
    double last;
    int moving;
};

static struct reference reference(struct Focal_Curve curve, float value, float velocity,
                                  float target, double zero_ms)
{
    struct reference result;
    memset(&result, 0, sizeof result);
    result.curve = curve;
    result.state.value = result.state.from = value;
    result.state.velocity = curve.kind == FOCAL_CURVE_TIMED ? 0.0f : velocity;
    result.target = target;
    result.last = zero_ms;
    result.moving = 1;
    return result;
}

/* One step to `now`. At rest the table leaves no velocity, a clamp stop
 * included. */
static void reference_to(struct reference *ref, double now)
{
    float dt = (float)(now - ref->last);
    if (ref->cap_ms > 0.0f && dt > ref->cap_ms) dt = ref->cap_ms;
    ref->last = now;
    if (!ref->moving) return;
    ref->moving = Focal_Curve_step(&ref->curve, &ref->state, ref->target, dt, 0);
    if (!ref->moving) ref->state.velocity = 0.0f;
}

static void expect_matches(int *utest_result, int slot, const struct reference *ref)
{
    EXPECT_EQ(shown(slot)->state.value, ref->state.value);
    EXPECT_EQ(shown(slot)->state.velocity, ref->state.velocity);
    EXPECT_EQ(shown(slot)->phase, ref->moving ? FOCAL_ANIMATION_MOVING : FOCAL_ANIMATION_REST);
}

static struct Focal_AnimationRecord ZERO_RECORD;

static int is_zero(const struct Focal_AnimationRecord *record)
{
    return memcmp(record, &ZERO_RECORD, sizeof *record) == 0;
}

static struct Focal_Curve rested_spring(float omega)
{
    struct Focal_Curve curve = Focal_Curve_spring(omega, 1.0f);
    curve.rest_distance = 0.5f;
    curve.rest_velocity = 10.0f;
    return curve;
}

/* ---- Every curve kind ------------------------------------------------------ */

/* A record stepped at 18.33 ms equals the curve stepped the same. */
static void follows_its_curve(int *utest_result, struct Focal_Curve curve, float value,
                              float velocity, float target)
{
    struct reference ref;
    unsigned int frame;
    begin();
    ref = reference(curve, value, velocity, target, h.now);
    ASSERT_EQ(fly(1, flight_from(curve, value, velocity, target)), 0);
    commit();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    for (frame = 0; frame < 600 && ref.moving; ++frame) {
        draw();
        reference_to(&ref, h.now);
        expect_matches(utest_result, 0, &ref);
        EXPECT_EQ(h.step.moving, ref.moving);
        EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), ref.moving ? 0u : 1u);
    }
    EXPECT_FALSE(ref.moving);
    EXPECT_TRUE(frame > 1);
    EXPECT_EQ(shown(0)->rest_ms, h.now);
}

UTEST(table, a_record_follows_each_kind_of_curve)
{
    struct Focal_Curve curve;

    follows_its_curve(utest_result, rested_spring(18.2574f), 320.0f, -900.0f, 0.0f);

    curve = Focal_Curve_spring(18.2574f, 1.0f);
    curve.limits = FOCAL_CURVE_NO_OVERSHOOT | FOCAL_CURVE_CLAMP;
    curve.maximum = 640.0f;
    curve.end_ms = 500.0f;
    follows_its_curve(utest_result, curve, 640.0f, 0.0f, 0.0f);
    /* It crosses its target before its end time. */
    follows_its_curve(utest_result, curve, 300.0f, -9000.0f, 0.0f);

    curve = Focal_Curve_springPoles(6.372f, 96.1008f);
    curve.limits = FOCAL_CURVE_ACCELERATION;
    curve.max_acceleration = 56888.0f;
    curve.rest_distance = 0.88f;
    curve.rest_velocity = 5.63f;
    follows_its_curve(utest_result, curve, 0.0f, 0.0f, 3000.0f);

    curve = Focal_Curve_springBounce(0.5f, 0.3f, 0.0f);
    curve.limits = FOCAL_CURVE_REST_NORM;
    curve.rest_distance = 0.01f;
    follows_its_curve(utest_result, curve, 0.0f, -900.0f, 100.0f);

    curve = Focal_Curve_decay(2.002f, 17.67f);
    follows_its_curve(utest_result, curve, 10000.0f, 2500.0f, 0.0f);
    /* It stops on a bound: at rest there, with no velocity left. */
    curve.limits = FOCAL_CURVE_CLAMP;
    curve.maximum = 10300.0f;
    follows_its_curve(utest_result, curve, 10000.0f, 2500.0f, 0.0f);
    EXPECT_EQ(shown(0)->state.value, 10300.0f);
    EXPECT_EQ(shown(0)->state.stopped, 1);

    follows_its_curve(utest_result, Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR), 0.0f, 0.0f,
                      480.0f);
    follows_its_curve(utest_result, Focal_Curve_timed(200.0f, FOCAL_EASE_OUT_CUBIC), 480.0f,
                      0.0f, -20.0f);
    follows_its_curve(utest_result, Focal_Curve_bezier(250.0f, 0.42f, 0.0f, 0.58f, 1.0f), 1.0f,
                      0.0f, 0.0f);
}

/* ---- The commit and time zero ---------------------------------------------- */

UTEST(table, a_late_commit_changes_nothing_moving_and_starts_at_its_first_drawn_frame)
{
    const unsigned int lates[] = {1, 2, 5};
    const struct Focal_Curve spring = rested_spring(10.9096f);
    const struct Focal_Curve fling = Focal_Curve_decay(2.002f, 17.67f);
    unsigned int i, frame;
    for (i = 0; i < 3; ++i) {
        struct Focal_AnimationRecord before;
        struct Focal_Flight release;
        struct reference moving, released, early;
        begin();
        moving = reference(spring, 300.0f, 0.0f, 0.0f, h.now);
        ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
        commit();
        for (frame = 0; frame < 3; ++frame) {
            draw();
            reference_to(&moving, h.now);
            expect_matches(utest_result, 0, &moving);
        }
        /* Two flights whose time zero is at presentation: a release that
         * stays put for two drawn frames, and one with no held frames whose
         * first frame is already 17 ms in. Their commit is late. */
        release = flight_from(fling, 1000.0f, 2500.0f, 0.0f);
        release.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
        release.hold_frames = 2;
        ASSERT_EQ(fly(2, release), 1);
        release.hold_frames = 0;
        release.delay_ms = -17.0f;
        ASSERT_EQ(fly(3, release), 2);
        for (frame = 0; frame < lates[i]; ++frame) {
            draw();
            reference_to(&moving, h.now);
            expect_matches(utest_result, 0, &moving);
            EXPECT_EQ(shown(1)->id, 0u);
            EXPECT_EQ(shown(2)->id, 0u);
        }
        memcpy(&before, shown(0), sizeof before);
        commit();
        EXPECT_EQ(memcmp(&before, shown(0), sizeof before), 0);
        EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_WAITING);
        EXPECT_EQ(shown(1)->zero_taken, 0);
        EXPECT_EQ(shown(2)->zero_taken, 0);
        /* The first drawn frame: the one with no held frames takes its time
         * zero and shows 17 ms of the flight, however late the commit was;
         * the release stays put. */
        draw();
        reference_to(&moving, h.now);
        expect_matches(utest_result, 0, &moving);
        EXPECT_EQ(shown(2)->zero_taken, 1);
        EXPECT_EQ(shown(2)->zero_ms, h.now + (double)-17.0f);
        EXPECT_EQ(shown(2)->last_ms, h.now);
        early = reference(fling, 1000.0f, 2500.0f, 0.0f, h.now + (double)-17.0f);
        reference_to(&early, h.now);
        expect_matches(utest_result, 2, &early);
        EXPECT_NEAR(shown(2)->state.value, 1000.0f + 2500.0f * 0.017f, 1.0f);
        EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_WAITING);
        EXPECT_EQ(shown(1)->held, 1);
        EXPECT_EQ(shown(1)->zero_taken, 0);
        EXPECT_EQ(shown(1)->state.value, 1000.0f);
        /* The second: the release's last held frame is its time zero. */
        draw();
        reference_to(&moving, h.now);
        reference_to(&early, h.now);
        expect_matches(utest_result, 0, &moving);
        expect_matches(utest_result, 2, &early);
        EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_WAITING);
        EXPECT_EQ(shown(1)->held, 2);
        EXPECT_EQ(shown(1)->zero_taken, 1);
        EXPECT_EQ(shown(1)->zero_ms, h.now);
        EXPECT_EQ(shown(1)->state.value, 1000.0f);
        EXPECT_EQ(shown(1)->state.velocity, 2500.0f);
        released = reference(fling, 1000.0f, 2500.0f, 0.0f, h.now);
        /* From there each steps from frame to frame: the release's first
         * moving frame is a whole frame interval in. */
        for (frame = 0; frame < 4; ++frame) {
            draw();
            reference_to(&moving, h.now);
            reference_to(&released, h.now);
            reference_to(&early, h.now);
            expect_matches(utest_result, 0, &moving);
            expect_matches(utest_result, 1, &released);
            expect_matches(utest_result, 2, &early);
            EXPECT_EQ(shown(1)->last_ms, h.now);
        }
        EXPECT_NEAR(shown(1)->state.elapsed_ms, (float)(4 * FRAME), 1e-3f);
    }
}

UTEST(table_rules, held_frames_stay_put_and_the_last_is_time_zero)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    struct Focal_Flight flight;
    struct reference ref;
    unsigned int frame;
    double zero;
    begin();
    /* Three held frames and a negative delay: every held frame sets time
     * zero, the third keeps it, and none of them moves although its time
     * zero is past. */
    flight = flight_from(spring, 320.0f, 0.0f, 0.0f);
    flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    flight.hold_frames = 3;
    flight.delay_ms = -5.0f;
    ASSERT_EQ(fly(1, flight), 0);
    /* One held frame and a delay longer than a frame. */
    flight.hold_frames = 1;
    flight.delay_ms = 30.0f;
    ASSERT_EQ(fly(2, flight), 1);
    bind(1, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    commit();
    for (frame = 1; frame <= 3; ++frame) {
        draw();
        EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
        EXPECT_EQ((unsigned int)shown(0)->held, frame);
        EXPECT_EQ(shown(0)->zero_taken, frame == 3);
        EXPECT_EQ(shown(0)->zero_ms, h.now + (double)-5.0f);
        EXPECT_EQ(shown(0)->state.value, 320.0f);
        EXPECT_EQ(shown(0)->state.elapsed_ms, 0.0f);
        /* A held frame is drawn: its starting value is written, and the
         * next refresh is wanted. */
        ASSERT_EQ(h.write_count, 1u);
        EXPECT_EQ(h.writes[0].value, 320.0f);
        EXPECT_TRUE(h.step.moving);
        EXPECT_FALSE(h.step.waiting);
    }
    /* The frame after steps a whole frame interval, and the 5 ms more its
     * delay started it early. */
    ref = reference(spring, 320.0f, 0.0f, 0.0f, h.now + (double)-5.0f);
    draw();
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_NEAR(shown(0)->state.elapsed_ms, (float)(FRAME + 5.0), 1e-3f);

    /* The other took its time zero at its one held frame, the first drawn:
     * 30 ms after it, it starts. */
    zero = h.now - 3.0 * FRAME + 30.0;
    EXPECT_EQ(shown(1)->held, 1);
    EXPECT_EQ(shown(1)->zero_taken, 1);
    EXPECT_NEAR(shown(1)->zero_ms, zero, 1e-6);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_NEAR(shown(1)->state.elapsed_ms, (float)(3.0 * FRAME - 30.0), 1e-3f);
}

UTEST(table_rules, a_held_flight_that_waits_for_its_delay_asks_for_that_time)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    struct Focal_Flight flight;
    struct reference ref;
    double zero;
    begin();
    flight = flight_from(spring, 320.0f, 0.0f, 0.0f);
    flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    flight.hold_frames = 1;
    flight.delay_ms = 30.0f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    /* Its held frame is drawn, and wants the next refresh. */
    draw();
    zero = h.now + (double)30.0f;
    EXPECT_EQ(shown(0)->zero_taken, 1);
    EXPECT_EQ(shown(0)->zero_ms, zero);
    EXPECT_TRUE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_EQ(h.step.wake_ms, 0.0);
    /* After it, it waits for its time zero as any delayed flight does. */
    draw();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_FALSE(h.step.moving);
    EXPECT_TRUE(h.step.waiting);
    EXPECT_EQ(h.step.wake_ms, zero);
    ref = reference(spring, 320.0f, 0.0f, 0.0f, zero);
    draw();
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_TRUE(h.step.moving);
}

UTEST(table_rules, time_zero_at_presentation_is_the_first_drawn_frame)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    struct Focal_Flight flight;
    struct reference ref;
    begin();
    flight = flight_from(spring, 320.0f, 0.0f, 0.0f);
    flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    flight.start_ms = 1.0; /* not read */
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    EXPECT_EQ(shown(0)->zero_taken, 0);
    /* However late the first frame is, it shows the starting value: a step
     * of no time. */
    draw_at(h.now + 140.0);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(shown(0)->zero_taken, 1);
    EXPECT_EQ(shown(0)->zero_ms, h.now);
    EXPECT_EQ(shown(0)->last_ms, h.now);
    EXPECT_EQ(shown(0)->state.value, 320.0f);
    EXPECT_EQ(shown(0)->state.elapsed_ms, 0.0f);
    EXPECT_TRUE(h.step.moving);
    ref = reference(spring, 320.0f, 0.0f, 0.0f, h.now);
    draw();
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_TRUE(shown(0)->state.value < 320.0f);
}

UTEST(table_rules, a_delay_at_presentation_counts_from_the_first_drawn_frame)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    struct Focal_Flight flight;
    struct reference ref;
    double zero;
    begin();
    flight = flight_from(spring, 320.0f, 0.0f, 0.0f);
    flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    flight.delay_ms = 30.0f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    draw();
    zero = h.now + 30.0;
    EXPECT_EQ(shown(0)->zero_taken, 1);
    EXPECT_EQ(shown(0)->zero_ms, zero);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_FALSE(h.step.moving);
    EXPECT_TRUE(h.step.waiting);
    EXPECT_EQ(h.step.wake_ms, zero);
    draw(); /* 18.33 ms on: still before it */
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(0)->state.value, 320.0f);
    draw(); /* 36.66 ms on: 6.66 ms into the flight */
    ref = reference(spring, 320.0f, 0.0f, 0.0f, zero);
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_EQ(shown(0)->last_ms, h.now);
}

UTEST(table, a_flight_with_a_start_time_starts_there_however_late_the_commit)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct Focal_Flight flight;
    struct reference ref;
    unsigned int frame;
    double start;
    begin();
    start = h.now;
    flight = flight_from(spring, 300.0f, 0.0f, 0.0f);
    flight.delay_ms = 0.91f;
    ASSERT_EQ(fly(1, flight), 0);
    for (frame = 0; frame < 5; ++frame) {
        draw();
        EXPECT_FALSE(h.step.moving);
        EXPECT_EQ(h.write_count, 0u);
    }
    commit();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(0)->zero_taken, 1);
    EXPECT_EQ(shown(0)->zero_ms, start + (double)0.91f);
    /* Its first drawn frame is six frames into the flight. */
    draw();
    ref = reference(spring, 300.0f, 0.0f, 0.0f, start + (double)0.91f);
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_TRUE(shown(0)->state.elapsed_ms > 100.0f);
    draw();
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
}

UTEST(table_rules, a_step_is_limited_to_its_cap_and_the_clock_moves_on_regardless)
{
    const struct Focal_Curve spring = rested_spring(6.0f);
    struct Focal_Flight flight;
    struct reference ref;
    begin();
    ref = reference(spring, 300.0f, 0.0f, 0.0f, h.now);
    ref.cap_ms = 100.0f;
    flight = flight_from(spring, 300.0f, 0.0f, 0.0f);
    flight.step_cap_ms = 100.0f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    /* The step that starts it is capped. */
    draw_at(h.now + 250.0);
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_EQ(shown(0)->state.elapsed_ms, 100.0f);
    EXPECT_EQ(shown(0)->last_ms, h.now);
    /* So is a step while it moves, and the next one counts from this frame,
     * not from where the cap left off. */
    draw_at(h.now + 160.0);
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_EQ(shown(0)->state.elapsed_ms, 200.0f);
    draw();
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_NEAR(shown(0)->state.elapsed_ms, 218.33f, 1e-3f);
    /* A clock that steps back steps nothing. */
    draw_at(h.now - 40.0);
    EXPECT_EQ(shown(0)->state.value, ref.state.value);
    EXPECT_EQ(shown(0)->last_ms, h.now);
}

UTEST(table_rules, times_wrap_with_the_32_bit_clock)
{
    const struct Focal_Curve spring = rested_spring(6.0f);
    struct Focal_Flight flight;
    struct reference moving, delayed;
    begin();
    h.now = 4294967290.0;
    flight = flight_from(spring, 300.0f, 0.0f, 0.0f);
    ASSERT_EQ(fly(1, flight), 0);
    flight.delay_ms = 20.0f; /* its time zero is past the wrap, at 14 */
    ASSERT_EQ(fly(2, flight), 1);
    commit();
    moving = reference(spring, 300.0f, 0.0f, 0.0f, 0.0);
    delayed = moving;
    draw_at(4294967295.0);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(shown(0)->state.elapsed_ms, 5.0f);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_WAITING);
    Focal_Curve_step(&moving.curve, &moving.state, 0.0f, 5.0f, 0);
    /* The clock wraps: 8 is 9 ms after 4294967295, and 6 ms before 14. */
    draw_at(8.0);
    Focal_Curve_step(&moving.curve, &moving.state, 0.0f, 9.0f, 0);
    expect_matches(utest_result, 0, &moving);
    EXPECT_EQ(shown(0)->state.elapsed_ms, 14.0f);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(1)->state.value, 300.0f);
    draw_at(20.0);
    Focal_Curve_step(&delayed.curve, &delayed.state, 0.0f, 6.0f, 0);
    expect_matches(utest_result, 1, &delayed);
    EXPECT_EQ(shown(1)->state.elapsed_ms, 6.0f);
}

UTEST(table_rules, a_flight_starts_at_the_commit)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_OUT_CUBIC);
    struct Focal_AnimationRecord *record = &h.presented.records[0];
    struct Focal_Flight flight;
    begin();
    flight = flight_from(spring, 320.0f, -900.0f, 0.0f);
    flight.start_ms = 6000.0;
    flight.delay_ms = 7.698f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    /* The presented record takes the id, generation and flight. */
    EXPECT_EQ(record->id, 1u);
    EXPECT_EQ(record->generation, wanted(0)->generation);
    EXPECT_EQ(record->flight.target, 0.0f);
    EXPECT_EQ(record->flight.curve.omega, 18.2574f);
    EXPECT_EQ(record->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(record->zero_taken, 1);
    EXPECT_EQ(record->zero_ms, 6000.0 + (double)7.698f);
    EXPECT_EQ(record->state.value, 320.0f);
    EXPECT_EQ(record->state.velocity, -900.0f);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_NONE);

    /* A later flight keeps the value and velocity and clears the rest. */
    record->state.value = 111.0f;
    record->state.velocity = 222.0f;
    record->state.elapsed_ms = 77.0f;
    record->state.turned = record->state.stopped = 1;
    record->on_then = 1;
    record->held = 3;
    record->phase = FOCAL_ANIMATION_MOVING;
    ASSERT_EQ(fly(1, flight_to(spring, 500.0f)), 0);
    commit();
    EXPECT_EQ(record->flight.target, 500.0f);
    EXPECT_EQ(record->state.value, 111.0f);
    EXPECT_EQ(record->state.velocity, 222.0f);
    EXPECT_EQ(record->state.elapsed_ms, 0.0f);
    EXPECT_EQ(record->state.turned, 0);
    EXPECT_EQ(record->state.stopped, 0);
    EXPECT_EQ(record->on_then, 0);
    EXPECT_EQ(record->held, 0);
    EXPECT_EQ(record->phase, FOCAL_ANIMATION_WAITING);

    /* SET_VALUE replaces the value only; SET_VELOCITY the velocity only. */
    flight = flight_to(spring, 500.0f);
    flight.flags = FOCAL_FLIGHT_SET_VALUE;
    flight.value = 9.0f;
    flight.velocity = 8.0f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    EXPECT_EQ(record->state.value, 9.0f);
    EXPECT_EQ(record->state.velocity, 222.0f);
    flight.flags = FOCAL_FLIGHT_SET_VELOCITY;
    flight.value = 7.0f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    EXPECT_EQ(record->state.value, 9.0f);
    EXPECT_EQ(record->state.velocity, 8.0f);

    /* A TIMED curve takes velocity 0, kept or given, and `from` the
     * starting value. */
    ASSERT_EQ(fly(1, flight_to(timed, 500.0f)), 0);
    commit();
    EXPECT_EQ(record->state.velocity, 0.0f);
    EXPECT_EQ(record->state.from, 9.0f);
    flight = flight_from(timed, 40.0f, 900.0f, 500.0f);
    flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    EXPECT_EQ(record->state.velocity, 0.0f);
    EXPECT_EQ(record->state.from, 40.0f);
    EXPECT_EQ(record->state.value, 40.0f);
    /* With AT_PRESENTATION time zero is not known yet. */
    EXPECT_EQ(record->zero_taken, 0);
}

UTEST(table, a_new_flight_for_a_moving_record_is_continuous)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct reference ref;
    float value, velocity;
    unsigned int frame;
    begin();
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    commit();
    for (frame = 0; frame < 5; ++frame) draw();
    value = shown(0)->state.value;
    velocity = shown(0)->state.velocity;
    EXPECT_TRUE(value < 290.0f && value > 10.0f);
    EXPECT_TRUE(velocity < -100.0f);
    /* A new target mid-flight keeps the value and velocity it has. */
    ASSERT_EQ(fly(1, flight_to(spring, 500.0f)), 0);
    commit();
    EXPECT_EQ(shown(0)->state.value, value);
    EXPECT_EQ(shown(0)->state.velocity, velocity);
    ref = reference(spring, value, velocity, 500.0f, h.now);
    for (frame = 0; frame < 6; ++frame) {
        draw();
        reference_to(&ref, h.now);
        expect_matches(utest_result, 0, &ref);
    }
    /* It first carries on the way it was going. */
    EXPECT_TRUE(ref.moving);
}

/* ---- Slots, requests, generations ------------------------------------------- */

UTEST(table_rules, a_record_has_the_same_slot_in_both_tables)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    static struct storage empty;
    struct Focal_AnimationValue value;
    begin();
    /* fly takes the id's slot, or the first free one. */
    EXPECT_EQ(fly(70, flight_from(spring, 1.0f, 0.0f, 0.0f)), 0);
    EXPECT_EQ(fly(90, flight_from(spring, 2.0f, 0.0f, 0.0f)), 1);
    EXPECT_EQ(fly(70, flight_from(spring, 3.0f, 0.0f, 0.0f)), 0);
    EXPECT_EQ(wanted(0)->id, 70u);
    EXPECT_EQ(wanted(1)->id, 90u);
    /* A request never touches the presented table. */
    EXPECT_EQ(memcmp(&presented_storage, &empty, sizeof empty), 0);
    commit();
    EXPECT_EQ(shown(0)->id, 70u);
    EXPECT_EQ(shown(1)->id, 90u);
    EXPECT_EQ(shown(0)->state.value, 3.0f);
    /* remove keeps the id, and the slot, until the commit. */
    Focal_AnimationTable_remove(&h.model, 70);
    EXPECT_EQ(wanted(0)->id, 70u);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_REMOVE);
    EXPECT_TRUE(Focal_AnimationTable_value(&h.model, 70, &value));
    EXPECT_EQ(fly(110, flight_from(spring, 4.0f, 0.0f, 0.0f)), 2);
    EXPECT_EQ(shown(0)->id, 70u);
    /* The commit frees it in both tables at once, the whole record. */
    commit();
    EXPECT_TRUE(is_zero(wanted(0)));
    EXPECT_TRUE(is_zero(shown(0)));
    EXPECT_FALSE(Focal_AnimationTable_value(&h.model, 70, &value));
    EXPECT_EQ(shown(1)->id, 90u);
    EXPECT_EQ(shown(2)->id, 110u);
    EXPECT_EQ(fly(130, flight_from(spring, 5.0f, 0.0f, 0.0f)), 0);
    /* Removing an id the table does not hold does nothing. */
    Focal_AnimationTable_remove(&h.model, 999);
    Focal_AnimationTable_remove(&h.model, 0);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_FLY);
    EXPECT_EQ(wanted(1)->request, FOCAL_REQUEST_NONE);
}

UTEST(table_rules, two_flights_before_one_commit_leave_the_second)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    begin();
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    EXPECT_EQ(wanted(0)->generation, 1);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_FLY);
    ASSERT_EQ(fly(1, flight_from(spring, 200.0f, 50.0f, 100.0f)), 0);
    EXPECT_EQ(wanted(0)->generation, 2);
    EXPECT_EQ(h.model.generation, 2);
    commit();
    EXPECT_EQ(shown(0)->generation, 2);
    EXPECT_EQ(shown(0)->state.value, 200.0f);
    EXPECT_EQ(shown(0)->state.velocity, 50.0f);
    EXPECT_EQ(shown(0)->flight.target, 100.0f);
}

UTEST(table_rules, generations_come_from_one_counter_that_skips_0)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    begin();
    h.model.generation = 0xfffe;
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    EXPECT_EQ(wanted(0)->generation, 0xffff);
    ASSERT_EQ(fly(2, flight_from(spring, 300.0f, 0.0f, 0.0f)), 1);
    EXPECT_EQ(wanted(1)->generation, 1);
    ASSERT_EQ(fly(1, flight_to(spring, 0.0f)), 0);
    EXPECT_EQ(wanted(0)->generation, 2);
}

UTEST(table_rules, bind_unbind_and_watch_change_no_generation_and_restart_nothing)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct reference ref;
    unsigned int frame;
    begin();
    ref = reference(spring, 300.0f, 0.0f, 0.0f, h.now);
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    commit();
    for (frame = 0; frame < 9; ++frame) {
        if (frame == 2) {
            EXPECT_EQ(bind(1, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f)), 0);
        }
        if (frame == 4) Focal_AnimationTable_watch(&h.model, 1, -1000.0f, 1000.0f);
        if (frame == 6) Focal_AnimationTable_unbind(&h.model, 1);
        EXPECT_EQ(wanted(0)->generation, 1);
        EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_NONE);
        commit();
        EXPECT_EQ(shown(0)->generation, 1);
        draw();
        reference_to(&ref, h.now);
        expect_matches(utest_result, 0, &ref);
        EXPECT_EQ(h.write_count, frame >= 2 && frame < 6 ? 1u : 0u);
    }
    EXPECT_EQ(shown(0)->watch_armed, 1);
    EXPECT_EQ(shown(0)->watch_below, -1000.0f);
    EXPECT_EQ(shown(0)->watch_above, 1000.0f);
}

UTEST(table, flights_that_cannot_start_are_refused)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    struct Focal_Curve fling = Focal_Curve_decay(2.002f, 17.67f);
    static struct storage before;
    struct Focal_Flight flight;
    begin();
    fling.limits = FOCAL_CURVE_CLAMP;
    fling.maximum = 1600.0f;
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    memcpy(&before, &model_storage, sizeof before);

    /* A first flight has to say where it starts. */
    EXPECT_EQ(fly(2, flight_to(spring, 0.0f)), -1);
    /* THEN needs a curve that can stop on a clamp, and no group. */
    flight = flight_from(timed, 0.0f, 0.0f, 100.0f);
    flight.flags |= FOCAL_FLIGHT_THEN;
    flight.then = spring;
    EXPECT_EQ(fly(2, flight), -1);
    EXPECT_EQ(fly(1, flight), -1);
    flight = flight_from(fling, 1500.0f, 900.0f, 0.0f);
    flight.flags |= FOCAL_FLIGHT_THEN;
    flight.then = spring;
    flight.group = 3;
    EXPECT_EQ(fly(2, flight), -1);
    EXPECT_EQ(fly(1, flight), -1);
    /* 0 is a free slot, not an id. */
    EXPECT_EQ(fly(0, flight_from(spring, 300.0f, 0.0f, 0.0f)), -1);
    /* A refusal changes nothing. */
    EXPECT_EQ(memcmp(&before, &model_storage, sizeof before), 0);

    /* An id the table holds needs no SET_VALUE; THEN may continue onto a
     * TIMED curve. */
    EXPECT_EQ(fly(1, flight_to(spring, 0.0f)), 0);
    flight.group = 0;
    flight.then = timed;
    EXPECT_EQ(fly(2, flight), 1);
}

UTEST(table, a_full_table_asks_for_storage)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    static struct storage before;
    unsigned int i;
    begin();
    for (i = 0; i < RECORDS; ++i)
        ASSERT_EQ(fly(100 + i, flight_from(spring, 300.0f, 0.0f, 0.0f)), (int)i);
    memcpy(&before, &model_storage, sizeof before);
    EXPECT_EQ(fly(500, flight_from(spring, 300.0f, 0.0f, 0.0f)), FOCAL_ANIMATION_FULL);
    EXPECT_EQ(memcmp(&before, &model_storage, sizeof before), 0);
    /* An id it holds still flies; a removed one makes room at the commit. */
    EXPECT_EQ(fly(131, flight_to(spring, 9.0f)), 31);
    Focal_AnimationTable_remove(&h.model, 117);
    EXPECT_EQ(fly(500, flight_from(spring, 300.0f, 0.0f, 0.0f)), FOCAL_ANIMATION_FULL);
    commit();
    EXPECT_EQ(fly(500, flight_from(spring, 300.0f, 0.0f, 0.0f)), 17);

    /* A table with no storage yet is full too. */
    struct Focal_AnimationTable empty = {0};
    const struct Focal_Flight first = flight_from(spring, 300.0f, 0.0f, 0.0f);
    EXPECT_EQ(Focal_AnimationTable_fly(&empty, 1, &first), FOCAL_ANIMATION_FULL);
}

/* The same flights on tables moved to more storage mid-flight and on tables
 * left alone show the same frames. */
UTEST(table, moving_to_more_storage_changes_no_flight)
{
    enum { MORE = 2 * RECORDS };
    static struct Focal_AnimationRecord records[2][MORE];
    static struct Focal_AnimationBinding bindings[2][MORE];
    const struct Focal_Curve spring = rested_spring(10.9096f);
    float alone[12], moved[12];
    memset(records, 0xa5, sizeof records);
    memset(bindings, 0xa5, sizeof bindings);
    for (int grow = 0; grow < 2; ++grow) {
        begin();
        ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
        ASSERT_EQ(bind(1, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f)), 0);
        commit();
        for (int frame = 0; frame < 12; ++frame) {
            if (grow && frame == 5) {
                ASSERT_EQ(Focal_AnimationTable_move(&h.model, records[0], MORE, bindings[0],
                                                    MORE), 0);
                /* Tables of two sizes do not meet. */
                EXPECT_EQ(Focal_AnimationTable_commit(&h.presented, &h.model, 0, 0), -1);
                ASSERT_EQ(Focal_AnimationTable_move(&h.presented, records[1], MORE, bindings[1],
                                                    MORE), 0);
                memset(&model_storage, 0x5a, sizeof model_storage);
                memset(&presented_storage, 0x5a, sizeof presented_storage);
                EXPECT_EQ(fly(33, flight_from(spring, 1.0f, 0.0f, 0.0f)), 1);
                commit();
            }
            draw();
            (grow ? moved : alone)[frame] = written(40, FOCAL_ANIMATE_POSITION_X)->value;
        }
    }
    EXPECT_EQ(memcmp(alone, moved, sizeof alone), 0);
    /* Never to less than it holds, or more than a binding can name. */
    EXPECT_EQ(Focal_AnimationTable_move(&h.model, model_storage.records, RECORDS,
                                        model_storage.bindings, BINDINGS), -1);
    EXPECT_EQ(Focal_AnimationTable_move(&h.model, model_storage.records,
                                        FOCAL_ANIMATION_RECORDS_MAX + 1u,
                                        model_storage.bindings, BINDINGS), -1);
}

/* By field: the bytes between a value's fields are not set. */
static void expect_same_value(int *utest_result, const struct Focal_AnimationValue *a,
                              const struct Focal_AnimationValue *b)
{
    EXPECT_EQ(a->value, b->value);
    EXPECT_EQ(a->velocity, b->velocity);
    EXPECT_EQ(a->elapsed_ms, b->elapsed_ms);
    EXPECT_EQ(a->rest_ms, b->rest_ms);
    EXPECT_EQ(a->seen_ms, b->seen_ms);
    EXPECT_EQ(a->phase, b->phase);
}

/* A follower reads what the next frame will show, whatever the record is
 * doing: moving, requested, retargeted, held or at rest. */
static struct Focal_AnimationValue moments[2];
UTEST(table, a_value_read_ahead_is_what_the_frame_shows)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct Focal_Flight held = flight_from(spring, 80.0f, 0.0f, 0.0f);
    struct Focal_AnimationValue ahead, now;
    begin();
    held.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    held.hold_frames = 2;
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    ASSERT_EQ(fly(2, held), 1);
    for (int frame = 0; frame < 120; ++frame) {
        if (frame == 6) ASSERT_EQ(fly(1, flight_to(spring, 500.0f)), 0);
        for (int slot = 0; slot < 2; ++slot) {
            const double at = h.now + FRAME;
            ASSERT_TRUE(Focal_AnimationTable_value(&h.model, (uint32_t)slot + 1u, &now));
            ASSERT_TRUE(Focal_AnimationTable_valueAt(&h.model, (uint32_t)slot + 1u, at, &ahead));
            moments[slot] = ahead;
            /* Reading ahead changes nothing. */
            ASSERT_TRUE(Focal_AnimationTable_value(&h.model, (uint32_t)slot + 1u, &ahead));
            expect_same_value(utest_result, &now, &ahead);
        }
        commit();
        draw();
        for (int slot = 0; slot < 2; ++slot) {
            EXPECT_EQ(shown(slot)->state.value, moments[slot].value);
            EXPECT_EQ(shown(slot)->phase, moments[slot].phase);
        }
        commit();
    }
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(0)->state.value, 500.0f);
    EXPECT_FALSE(Focal_AnimationTable_valueAt(&h.model, 9, h.now, &ahead));
}

/* ---- Bindings and writing ---------------------------------------------------- */

UTEST(table_rules, a_binding_scales_offsets_clamps_and_rounds)
{
    struct Focal_AnimationBinding plain = binding(1, FOCAL_ANIMATE_POSITION_X, 100.0f, 2.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 10.0f), 120.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, -1000.0f), -1900.0f);
    /* minimum > maximum is no clamp; otherwise it clamps. */
    plain.minimum = 110.0f;
    plain.maximum = 130.0f;
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 10.0f), 120.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 0.0f), 110.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 99.0f), 130.0f);
    plain.minimum = plain.maximum = 125.0f;
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 10.0f), 125.0f);
    /* A scrim: opacity falls with the offset, between its two ends. */
    plain = binding(1, FOCAL_ANIMATE_OPACITY, 0.4f, -0.4f / 640.0f);
    plain.minimum = 0.0f;
    plain.maximum = 0.4f;
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 0.0f), 0.4f);
    EXPECT_NEAR(Focal_AnimationBinding_value(&plain, 320.0f), 0.2f, 1e-6f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 700.0f), 0.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, -5.0f), 0.4f);
    /* ROUND is to the nearest whole number, after the clamp. */
    plain = binding(1, FOCAL_ANIMATE_POSITION_Y, 0.0f, 1.0f);
    plain.flags = FOCAL_BINDING_ROUND;
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 2.4f), 2.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 2.6f), 3.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, -2.4f), -2.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, -2.6f), -3.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 3.0e9f), 3.0e9f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, -3.0e9f), -3.0e9f);
    plain.minimum = 0.0f;
    plain.maximum = 7.4f;
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, 9.0f), 7.0f);
    EXPECT_EQ(Focal_AnimationBinding_value(&plain, -9.0f), 0.0f);
}

UTEST(table_rules, bind_replaces_the_binding_of_the_same_layer_and_property)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct Focal_AnimationBinding wrong_slot = binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f);
    unsigned int i;
    begin();
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(spring, 300.0f, 0.0f, 0.0f)), 1);
    /* Without a record there is nothing to bind. */
    EXPECT_EQ(bind(3, wrong_slot), -1);
    EXPECT_EQ(bind(0, wrong_slot), -1);
    EXPECT_EQ(h.model.binding_count, 0);
    /* The binding's slot is the record's, whatever the caller left there. */
    wrong_slot.slot = 9;
    EXPECT_EQ(bind(2, wrong_slot), 0);
    EXPECT_EQ(h.model.bindings[0].slot, 1);
    EXPECT_EQ(bind(2, binding(40, FOCAL_ANIMATE_POSITION_Y, 0.0f, 1.0f)), 1);
    EXPECT_EQ(bind(2, binding(41, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f)), 2);
    /* Another record's binding of the same property is its own. */
    EXPECT_EQ(bind(1, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f)), 3);
    EXPECT_EQ(h.model.bindings[3].slot, 0);
    /* The same layer and property replaces. */
    EXPECT_EQ(bind(2, binding(40, FOCAL_ANIMATE_POSITION_Y, 5.0f, 2.0f)), 1);
    EXPECT_EQ(h.model.binding_count, 4);
    EXPECT_EQ(h.model.bindings[1].offset, 5.0f);
    EXPECT_EQ(h.model.bindings[1].scale, 2.0f);
    /* unbind drops all of an id's, and keeps the others in order. */
    Focal_AnimationTable_unbind(&h.model, 2);
    EXPECT_EQ(h.model.binding_count, 1);
    EXPECT_EQ(h.model.bindings[0].slot, 0);
    EXPECT_EQ(h.model.bindings[0].layer_id, 40u);
    Focal_AnimationTable_unbind(&h.model, 77);
    EXPECT_EQ(h.model.binding_count, 1);
    /* Full: a new binding is refused, a replacement is not. */
    for (i = 1; i < BINDINGS; ++i)
        ASSERT_EQ(bind(2, binding(100 + i, FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f)), (int)i);
    EXPECT_EQ(bind(2, binding(900, FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f)), FOCAL_ANIMATION_FULL);
    EXPECT_EQ(bind(1, binding(901, FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f)), FOCAL_ANIMATION_FULL);
    EXPECT_EQ(h.model.binding_count, BINDINGS);
    EXPECT_EQ(bind(2, binding(163, FOCAL_ANIMATE_OPACITY, 0.5f, 1.0f)), 63);
    EXPECT_EQ(h.model.bindings[63].offset, 0.5f);
    /* The commit copies them whole. */
    commit();
    EXPECT_EQ(h.presented.binding_count, BINDINGS);
    EXPECT_EQ(memcmp(h.presented.bindings, h.model.bindings, sizeof model_storage.bindings), 0);
}

UTEST(table, a_record_writes_while_it_flies_and_its_final_value_once)
{
    const struct Focal_Curve timed = Focal_Curve_timed(100.0f, FOCAL_EASE_LINEAR);
    const struct Focal_Curve brief = Focal_Curve_timed(10.0f, FOCAL_EASE_LINEAR);
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct Focal_AnimationBinding scrim = binding(41, FOCAL_ANIMATE_OPACITY, 1.0f, -0.1f);
    struct Focal_AnimationBinding row = binding(40, FOCAL_ANIMATE_POSITION_Y, 0.25f, 1.5f);
    struct Focal_Flight flight;
    unsigned int frame;
    float value;
    begin();
    scrim.minimum = 0.25f;
    scrim.maximum = 1.0f;
    row.flags = FOCAL_BINDING_ROUND;
    /* One record drives three properties; another ends at once and then
     * sits at rest with a binding of its own; a third waits for a later
     * start. */
    flight = flight_from(timed, 0.0f, 0.0f, 10.0f);
    ASSERT_EQ(fly(1, flight), 0);
    ASSERT_EQ(fly(2, flight_from(brief, 4.0f, 0.0f, 5.0f)), 1);
    flight = flight_from(spring, 77.0f, 0.0f, 0.0f);
    flight.delay_ms = 1000.0f;
    ASSERT_EQ(fly(3, flight), 2);
    EXPECT_EQ(bind(1, binding(40, FOCAL_ANIMATE_POSITION_X, 100.0f, 2.0f)), 0);
    EXPECT_EQ(bind(1, scrim), 1);
    EXPECT_EQ(bind(1, row), 2);
    EXPECT_EQ(bind(2, binding(50, FOCAL_ANIMATE_SCALE_X, 0.0f, 1.0f)), 3);
    EXPECT_EQ(bind(3, binding(60, FOCAL_ANIMATE_BOUNDS_ORIGIN_Y, 0.0f, 1.0f)), 4);
    commit();
    /* Nothing is written by the commit. */
    EXPECT_EQ(h.write_count, 0u);
    /* The brief record ends in its first step: its final value is written
     * once. */
    draw();
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(h.write_count, 5u);
    ASSERT_TRUE(written(50, FOCAL_ANIMATE_SCALE_X) != 0);
    EXPECT_EQ(written(50, FOCAL_ANIMATE_SCALE_X)->value, 5.0f);
    for (frame = 1; shown(0)->phase != FOCAL_ANIMATION_REST && frame < 20; ++frame) {
        value = shown(0)->state.value;
        EXPECT_NEAR(value, (float)(frame * FRAME / 10.0), 1e-3f);
        /* In the bindings' order: the moving record's three and the waiting
         * record's one, which holds its starting value. */
        ASSERT_EQ(h.write_count, frame == 1 ? 5u : 4u);
        EXPECT_EQ(h.writes[0].layer, 40u);
        EXPECT_EQ(h.writes[0].property, FOCAL_ANIMATE_POSITION_X);
        EXPECT_EQ(h.writes[0].value, 100.0f + 2.0f * value);
        EXPECT_EQ(h.writes[1].layer, 41u);
        EXPECT_EQ(h.writes[1].property, FOCAL_ANIMATE_OPACITY);
        EXPECT_EQ(h.writes[1].value, Focal_AnimationBinding_value(&scrim, value));
        EXPECT_EQ(h.writes[2].layer, 40u);
        EXPECT_EQ(h.writes[2].property, FOCAL_ANIMATE_POSITION_Y);
        EXPECT_EQ(h.writes[2].value, Focal_AnimationBinding_value(&row, value));
        ASSERT_TRUE(written(60, FOCAL_ANIMATE_BOUNDS_ORIGIN_Y) != 0);
        EXPECT_EQ(written(60, FOCAL_ANIMATE_BOUNDS_ORIGIN_Y)->value, 77.0f);
        draw();
    }
    /* The step that ends it writes its final value. */
    EXPECT_EQ(frame, 6u);
    EXPECT_EQ(shown(0)->state.value, 10.0f);
    ASSERT_EQ(h.write_count, 4u);
    EXPECT_EQ(h.writes[0].value, 120.0f);
    EXPECT_EQ(h.writes[1].value, 0.25f);
    EXPECT_EQ(h.writes[2].value, 15.0f);
    /* At rest it writes nothing, so an owner that sets the property itself
     * is not fought. */
    draw();
    ASSERT_EQ(h.write_count, 1u);
    EXPECT_EQ(h.writes[0].layer, 60u);
    commit();
    draw();
    EXPECT_EQ(h.write_count, 1u);
}

UTEST(table, a_binding_removed_mid_flight_is_released)
{
    const struct Focal_Curve spring = rested_spring(4.0f);
    const struct Focal_Curve timed = Focal_Curve_timed(10.0f, FOCAL_EASE_LINEAR);
    begin();
    ASSERT_EQ(fly(1, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(timed, 0.0f, 0.0f, 1.0f)), 1);
    ASSERT_EQ(fly(3, flight_from(spring, 300.0f, 0.0f, 0.0f)), 2);
    ASSERT_EQ(fly(4, flight_from(spring, 300.0f, 0.0f, 0.0f)), 3);
    bind(1, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    bind(1, binding(41, FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f));
    bind(2, binding(50, FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f));
    bind(3, binding(60, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    bind(4, binding(70, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    bind(4, binding(71, FOCAL_ANIMATE_POSITION_Y, 0.0f, 1.0f));
    commit();
    EXPECT_EQ(h.released_count, 0u);
    draw();
    draw();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(h.write_count, 5u);

    /* Unbound while moving: both layers go back to the layer commit. Unbound
     * at rest: nothing to hand back. Bound again with other numbers: still
     * bound. */
    Focal_AnimationTable_unbind(&h.model, 1);
    Focal_AnimationTable_unbind(&h.model, 2);
    EXPECT_EQ(bind(3, binding(60, FOCAL_ANIMATE_POSITION_X, 8.0f, 2.0f)), 0);
    commit();
    ASSERT_EQ(h.released_count, 2u);
    EXPECT_EQ(h.released[0], 40u);
    EXPECT_EQ(h.released[1], 41u);
    EXPECT_EQ(h.presented.binding_count, 3);
    draw();
    ASSERT_EQ(h.write_count, 3u);
    EXPECT_EQ(h.writes[0].layer, 60u);
    EXPECT_EQ(h.writes[0].value, 8.0f + 2.0f * shown(2)->state.value);
    /* The unbound record still moves. */
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);

    /* A record removed mid-flight releases its bindings; one removed at
     * rest does not. */
    bind(2, binding(50, FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f));
    commit();
    EXPECT_EQ(h.released_count, 0u);
    Focal_AnimationTable_remove(&h.model, 4);
    Focal_AnimationTable_remove(&h.model, 2);
    commit();
    ASSERT_EQ(h.released_count, 2u);
    EXPECT_EQ(h.released[0], 70u);
    EXPECT_EQ(h.released[1], 71u);
    EXPECT_EQ(h.model.binding_count, 1);
    EXPECT_EQ(h.presented.binding_count, 1);
    EXPECT_EQ(h.presented.bindings[0].layer_id, 60u);
    draw();
    EXPECT_EQ(h.write_count, 1u);

    /* A property another record takes over is released by the one that had
     * it, and written by the one that has it. */
    Focal_AnimationTable_unbind(&h.model, 3);
    bind(1, binding(60, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    commit();
    ASSERT_EQ(h.released_count, 1u);
    EXPECT_EQ(h.released[0], 60u);
    draw();
    ASSERT_EQ(h.write_count, 1u);
    EXPECT_EQ(h.writes[0].value, shown(0)->state.value);
}

/* ---- Continuing after a clamp stop ------------------------------------------- */

#define FLING_LIMIT 5300.0f

/* A fling toward the end of a list at 1600, and the bounce it continues on. */
static struct Focal_Flight fling_flight(float value, float velocity, float limit)
{
    struct Focal_Curve fling = Focal_Curve_decay(2.002f, 17.67f);
    struct Focal_Curve bounce = Focal_Curve_spring(10.9096f, 1.0f);
    struct Focal_Flight flight;
    fling.limits = FOCAL_CURVE_CLAMP;
    fling.minimum = 0.0f;
    fling.maximum = 1600.0f;
    bounce.rest_distance = 0.82f;
    bounce.rest_velocity = 50.0f;
    flight = flight_from(fling, value, velocity, 0.0f);
    flight.flags |= FOCAL_FLIGHT_THEN;
    flight.then = bounce;
    flight.then_target = 1600.0f;
    flight.then_velocity_limit = limit;
    return flight;
}

static void fling_continues(int *utest_result, float velocity, float limit)
{
    struct Focal_Flight flight;
    struct Focal_CurveState ref;
    double last;
    unsigned int frame, stop_frame = 0;
    int moving = 1, on_then = 0;
    begin();
    flight = fling_flight(1500.0f, velocity, limit);
    memset(&ref, 0, sizeof ref);
    ref.value = ref.from = 1500.0f;
    ref.velocity = velocity;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    last = h.now;
    for (frame = 1; moving && frame < 400; ++frame) {
        const float dt = (float)(h.now + FRAME - last);
        float used = 0.0f;
        draw();
        last = h.now;
        if (!on_then) {
            moving = Focal_Curve_step(&flight.curve, &ref, 0.0f, dt, &used);
            if (!moving) {
                /* The stop: the bounce takes what is left of this step. */
                ASSERT_EQ(ref.stopped, 1);
                ASSERT_EQ(ref.value, 1600.0f);
                EXPECT_TRUE(used > 0.0f && used < dt);
                if (limit != 0.0f && ref.velocity > limit) ref.velocity = limit;
                ref.from = ref.value;
                ref.elapsed_ms = 0.0f;
                ref.turned = ref.stopped = 0;
                on_then = 1;
                stop_frame = frame;
                moving = Focal_Curve_step(&flight.then, &ref, 1600.0f, dt - used, 0);
                ASSERT_TRUE(moving);
                /* Within the same step it is past the end, on the bounce,
                 * and has not finished. */
                EXPECT_TRUE(shown(0)->state.value > 1600.0f);
                EXPECT_EQ(shown(0)->on_then, 1);
                EXPECT_EQ(shown(0)->state.stopped, 0);
                EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 0u);
                EXPECT_FALSE(h.step.notify);
            }
        } else {
            moving = Focal_Curve_step(&flight.then, &ref, 1600.0f, dt, 0);
        }
        EXPECT_EQ(shown(0)->state.value, ref.value);
        EXPECT_EQ(shown(0)->state.velocity, ref.velocity);
        EXPECT_EQ(shown(0)->phase, moving ? FOCAL_ANIMATION_MOVING : FOCAL_ANIMATION_REST);
        EXPECT_EQ(shown(0)->on_then, on_then);
    }
    EXPECT_TRUE(stop_frame > 0);
    EXPECT_TRUE(frame > stop_frame + 10);
    /* It ends on the bounce's target, and is finished once. */
    EXPECT_EQ(shown(0)->state.value, 1600.0f);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 1u);
}

UTEST(table, a_fling_into_a_bound_continues_on_then_within_the_same_step)
{
    /* Slow enough to keep its velocity, and fast enough to have it limited. */
    fling_continues(utest_result, 1500.0f, FLING_LIMIT);
    fling_continues(utest_result, 9000.0f, FLING_LIMIT);
    /* A limit of 0 is none. */
    fling_continues(utest_result, 9000.0f, 0.0f);
}

UTEST(table, the_stop_velocity_is_limited_before_the_bounce)
{
    float limited, unlimited;
    begin();
    ASSERT_EQ(fly(1, fling_flight(1590.0f, 9000.0f, FLING_LIMIT)), 0);
    ASSERT_EQ(fly(2, fling_flight(1590.0f, 9000.0f, 0.0f)), 1);
    commit();
    draw();
    limited = shown(0)->state.value - 1600.0f;
    unlimited = shown(1)->state.value - 1600.0f;
    EXPECT_EQ(shown(0)->on_then, 1);
    EXPECT_EQ(shown(1)->on_then, 1);
    EXPECT_TRUE(limited > 0.0f);
    /* Both spent the same time past the end, at 5300 and at nearly 9000. */
    EXPECT_NEAR(unlimited / limited, 8980.0f / FLING_LIMIT, 0.01f);
    /* The limit is a magnitude: a fling into the start is limited too. */
    {
        struct Focal_Flight flight = fling_flight(10.0f, -9000.0f, FLING_LIMIT);
        flight.then_target = 0.0f;
        ASSERT_EQ(fly(3, flight), 2);
        commit();
        draw();
        EXPECT_EQ(shown(2)->on_then, 1);
        EXPECT_NEAR(shown(2)->state.value, -limited, 1e-3f);
    }
}

UTEST(table, a_fling_that_rests_inside_its_bounds_does_not_continue)
{
    struct Focal_Flight flight;
    struct Focal_CurveState at_release;
    unsigned int frame;
    float rest;
    begin();
    flight = fling_flight(500.0f, 600.0f, FLING_LIMIT);
    memset(&at_release, 0, sizeof at_release);
    at_release.value = 500.0f;
    at_release.velocity = 600.0f;
    rest = Focal_Curve_restValue(&flight.curve, &at_release, 0.0f);
    EXPECT_TRUE(rest > 700.0f && rest < 1600.0f);
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    for (frame = 0; shown(0)->phase != FOCAL_ANIMATION_REST && frame < 400; ++frame) draw();
    EXPECT_EQ(shown(0)->on_then, 0);
    EXPECT_EQ(shown(0)->state.stopped, 0);
    EXPECT_NEAR(shown(0)->state.value, rest, 0.01f);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 1u);
}

UTEST(table_rules, a_clamp_stop_continues_once_and_only_with_then)
{
    struct Focal_Flight flight;
    struct Focal_Curve further = Focal_Curve_decay(2.002f, 17.67f);
    unsigned int frame;
    begin();
    /* Without THEN the stop is the end: at rest on the bound. */
    flight = fling_flight(1590.0f, 9000.0f, 0.0f);
    flight.flags &= (uint8_t)~FOCAL_FLIGHT_THEN;
    ASSERT_EQ(fly(1, flight), 0);
    /* `then` is a decay that stops on a bound of its own: that stop is the
     * end too, although the flight has THEN. */
    further.limits = FOCAL_CURVE_CLAMP;
    further.maximum = 1650.0f;
    flight = fling_flight(1590.0f, 9000.0f, 0.0f);
    flight.then = further;
    ASSERT_EQ(fly(2, flight), 1);
    /* `then` is TIMED: it starts from the stop with no velocity. */
    flight = fling_flight(1590.0f, 9000.0f, 0.0f);
    flight.then = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    flight.then_target = 1500.0f;
    ASSERT_EQ(fly(3, flight), 2);
    commit();
    draw();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(0)->on_then, 0);
    EXPECT_EQ(shown(0)->state.value, 1600.0f);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(shown(0)->state.stopped, 1);
    EXPECT_EQ(shown(0)->rest_ms, h.now);

    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(1)->on_then, 1);
    EXPECT_EQ(shown(1)->state.value, 1650.0f);
    EXPECT_EQ(shown(1)->state.velocity, 0.0f);

    EXPECT_EQ(shown(2)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(shown(2)->on_then, 1);
    EXPECT_EQ(shown(2)->state.from, 1600.0f);
    EXPECT_EQ(shown(2)->state.velocity, 0.0f);
    EXPECT_TRUE(shown(2)->state.value < 1600.0f && shown(2)->state.value > 1590.0f);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 3u);
    for (frame = 0; shown(2)->phase != FOCAL_ANIMATION_REST && frame < 20; ++frame) draw();
    EXPECT_EQ(shown(2)->state.value, 1500.0f);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 7u);
}

/* ---- Groups -------------------------------------------------------------------- */

static struct Focal_Curve fluid_spring(float duration_s, float bounce, float precision)
{
    struct Focal_Curve curve = Focal_Curve_springBounce(duration_s, bounce, 0.0f);
    curve.limits = FOCAL_CURVE_REST_NORM;
    curve.rest_distance = precision;
    return curve;
}

/* 1 when `state` passes `curve`'s rest test: a step of no time runs the
 * rest tests only. */
static int passes(const struct Focal_Curve *curve, struct Focal_CurveState state, float target)
{
    return !Focal_Curve_step(curve, &state, target, 0.0f, 0);
}

UTEST(table, a_group_rests_together)
{
    struct Focal_Curve curves[3], unsnapped[3];
    const float from[3] = {0.0f, 300.0f, 1.0f}, to[3] = {100.0f, 20.0f, 0.96f};
    struct reference refs[3];
    unsigned int i, frame, early = 0;
    uint8_t group;
    int together = 0;
    begin();
    curves[0] = fluid_spring(0.15f, 0.0f, 0.01f);
    curves[1] = fluid_spring(0.6f, 0.3f, 0.01f);
    curves[2] = fluid_spring(0.3f, 0.15f, 0.0005f);
    group = Focal_AnimationTable_group(&h.model);
    EXPECT_EQ(group, 1);
    for (i = 0; i < 3; ++i) {
        struct Focal_Flight flight = flight_from(curves[i], from[i], 0.0f, to[i]);
        flight.group = group;
        ASSERT_EQ(fly(10 + i, flight), (int)i);
        /* What each member does while its group has not rested: the same
         * spring with no rest test, which never snaps. */
        unsnapped[i] = curves[i];
        unsnapped[i].rest_distance = -1.0f;
        refs[i] = reference(unsnapped[i], from[i], 0.0f, to[i], h.now);
    }
    /* The number is taken now. */
    EXPECT_EQ(Focal_AnimationTable_group(&h.model), 2);
    commit();
    for (frame = 0; !together && frame < 400; ++frame) {
        int passing = 0;
        draw();
        for (i = 0; i < 3; ++i) {
            reference_to(&refs[i], h.now);
            passing += passes(&curves[i], refs[i].state, to[i]);
        }
        together = passing == 3;
        if (passing && !together) ++early;
        for (i = 0; i < 3; ++i) {
            if (!together) {
                /* A member that passes alone keeps integrating. */
                expect_matches(utest_result, (int)i, &refs[i]);
            } else {
                EXPECT_EQ(shown((int)i)->phase, FOCAL_ANIMATION_REST);
                EXPECT_EQ(shown((int)i)->state.value, to[i]);
                EXPECT_EQ(shown((int)i)->state.velocity, 0.0f);
                EXPECT_EQ(shown((int)i)->rest_ms, h.now);
            }
        }
        EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), together ? 7u : 0u);
        EXPECT_EQ(h.step.moving, !together);
    }
    EXPECT_TRUE(together);
    /* The quick member passed many frames before the group rested. */
    EXPECT_TRUE(early > 10);
}

UTEST(table, a_waiting_member_keeps_its_group_from_resting)
{
    const struct Focal_Curve quick = fluid_spring(0.15f, 0.0f, 0.01f);
    struct Focal_Flight flight;
    unsigned int frame;
    begin();
    flight = flight_from(quick, 0.0f, 0.0f, 100.0f);
    flight.group = 4;
    ASSERT_EQ(fly(1, flight), 0);
    ASSERT_EQ(fly(2, flight), 1);
    flight.delay_ms = 1000.0f;
    ASSERT_EQ(fly(3, flight), 2);
    /* Another group, and a record in none, rest on their own. */
    flight.delay_ms = 0.0f;
    flight.group = 5;
    ASSERT_EQ(fly(4, flight), 3);
    flight.group = 0;
    ASSERT_EQ(fly(5, flight), 4);
    commit();
    for (frame = 0; frame < 50; ++frame) draw();
    /* 900 ms on, the first two are within their rest test and still move. */
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(shown(2)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_NEAR(shown(0)->state.value, 100.0f, 0.01f);
    EXPECT_TRUE(passes(&quick, shown(0)->state, 100.0f));
    EXPECT_EQ(shown(3)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(4)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 0x18u);
    EXPECT_TRUE(h.step.moving);
    /* Once the third has flown, the three rest in one step. */
    for (frame = 0; shown(2)->phase != FOCAL_ANIMATION_REST && frame < 100; ++frame) {
        EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
        EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_MOVING);
        draw();
    }
    EXPECT_TRUE(frame > 10);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(0)->rest_ms, h.now);
    EXPECT_EQ(shown(1)->rest_ms, h.now);
    EXPECT_EQ(shown(2)->rest_ms, h.now);
    EXPECT_EQ(shown(0)->state.value, 100.0f);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 0x1fu);
}

UTEST(table, a_group_member_that_ends_by_its_own_rule_rests_alone)
{
    struct Focal_Curve ending = Focal_Curve_spring(18.2574f, 1.0f);
    const struct Focal_Curve slow = fluid_spring(0.6f, 0.3f, 0.01f);
    struct Focal_Flight flight;
    unsigned int frame;
    begin();
    ending.end_ms = 100.0f;
    flight = flight_from(ending, 0.0f, 0.0f, 100.0f);
    flight.group = 1;
    ASSERT_EQ(fly(1, flight), 0);
    flight = flight_from(slow, 0.0f, 0.0f, 100.0f);
    flight.group = 1;
    ASSERT_EQ(fly(2, flight), 1);
    commit();
    for (frame = 0; frame < 6; ++frame) draw();
    /* Its end time has come: at rest on its target, alone. */
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(0)->state.value, 100.0f);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(shown(0)->rest_ms, h.now);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 1u);
    /* A member at rest does not keep the others from resting. */
    for (frame = 0; shown(1)->phase != FOCAL_ANIMATION_REST && frame < 400; ++frame) draw();
    EXPECT_EQ(shown(1)->state.value, 100.0f);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 3u);
    EXPECT_TRUE(shown(1)->rest_ms > shown(0)->rest_ms + 200.0);
}

UTEST(table_rules, a_group_number_is_one_no_record_uses)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct Focal_Flight flight;
    begin();
    EXPECT_EQ(Focal_AnimationTable_group(&h.model), 1);
    flight = flight_from(spring, 300.0f, 0.0f, 0.0f);
    flight.group = 1;
    ASSERT_EQ(fly(1, flight), 0);
    flight.group = 3;
    ASSERT_EQ(fly(2, flight), 1);
    EXPECT_EQ(Focal_AnimationTable_group(&h.model), 2);
    flight.group = 2;
    ASSERT_EQ(fly(3, flight), 2);
    EXPECT_EQ(Focal_AnimationTable_group(&h.model), 4);
    /* A number is free again once the record that used it is gone. */
    Focal_AnimationTable_remove(&h.model, 1);
    EXPECT_EQ(Focal_AnimationTable_group(&h.model), 4);
    commit();
    EXPECT_EQ(Focal_AnimationTable_group(&h.model), 1);
}

/* ---- The watch ------------------------------------------------------------------ */

UTEST(table, the_watch_fires_once_per_arming)
{
    const struct Focal_Curve coast = Focal_Curve_decay(0.5f, 1.0f);
    unsigned int frame;
    begin();
    ASSERT_EQ(fly(1, flight_from(coast, 0.0f, 1000.0f, 0.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(coast, 0.0f, 1000.0f, 0.0f)), 1);
    Focal_AnimationTable_watch(&h.model, 2, -50.0f, 100.0f);
    EXPECT_EQ(wanted(1)->watch_armed, 1);
    commit();
    EXPECT_EQ(h.watched, 0u);
    /* Inside its range nothing is reported. */
    for (frame = 0; shown(1)->state.value <= 100.0f && frame < 20; ++frame) {
        EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
        EXPECT_FALSE(h.step.notify);
        draw();
    }
    EXPECT_EQ(frame, 6u);
    /* The step that takes it out sets its bit, and asks for a UI step until
     * the commit collects it. */
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 2u);
    EXPECT_TRUE(h.step.notify);
    EXPECT_EQ(shown(1)->watch_fired, shown(1)->watch_armed);
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 2u);
    EXPECT_TRUE(h.step.notify);
    commit();
    EXPECT_EQ(h.watched, 2u);
    EXPECT_EQ(h.finished, 0u);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
    /* It stays outside and is not reported again. */
    for (frame = 0; frame < 4; ++frame) {
        draw();
        EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
        EXPECT_FALSE(h.step.notify);
        commit();
        EXPECT_EQ(h.watched, 0u);
    }
    /* Armed again for a range it is already outside, it fires at once: at
     * the next step while it moves. */
    Focal_AnimationTable_watch(&h.model, 2, -50.0f, 100.0f);
    Focal_AnimationTable_watch(&h.model, 1, shown(0)->state.value + 500.0f, 1.0e9f);
    commit();
    EXPECT_EQ(h.watched, 0u);
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 3u);
    commit();
    EXPECT_EQ(h.watched, 3u);
    draw();
    commit();
    EXPECT_EQ(h.watched, 0u);
    /* Two arms before one commit are one arming, with the later range. */
    Focal_AnimationTable_watch(&h.model, 2, -50.0f, 100.0f);
    Focal_AnimationTable_watch(&h.model, 2, -50.0f, 1.0e9f);
    commit();
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
    EXPECT_TRUE(shown(1)->watch_fired != shown(1)->watch_armed);
}

UTEST(table, a_watch_armed_on_a_record_at_rest_reports_at_the_commit)
{
    const struct Focal_Curve timed = Focal_Curve_timed(10.0f, FOCAL_EASE_LINEAR);
    const struct Focal_Curve coast = Focal_Curve_decay(0.5f, 1.0f);
    struct Focal_Flight flight;
    begin();
    ASSERT_EQ(fly(1, flight_from(timed, 0.0f, 0.0f, 10.0f)), 0);
    commit();
    draw();
    commit();
    EXPECT_EQ(h.finished, 1u);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    /* Outside the range already: reported by the commit that carries the
     * watch, with no step. */
    Focal_AnimationTable_watch(&h.model, 1, 20.0f, 30.0f);
    commit();
    EXPECT_EQ(h.watched, 1u);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
    commit();
    EXPECT_EQ(h.watched, 0u);
    /* Inside the range: it stays live while the record rests. */
    Focal_AnimationTable_watch(&h.model, 1, 0.0f, 20.0f);
    commit();
    EXPECT_EQ(h.watched, 0u);
    draw();
    commit();
    EXPECT_EQ(h.watched, 0u);
    EXPECT_FALSE(h.step.notify);
    /* And fires when a later flight takes the value out. */
    flight = flight_to(coast, 0.0f);
    flight.flags = FOCAL_FLIGHT_SET_VELOCITY;
    flight.velocity = 1000.0f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    EXPECT_EQ(h.watched, 0u);
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 1u);
    commit();
    EXPECT_EQ(h.watched, 1u);
}

UTEST(table_rules, the_watch_counters_wrap)
{
    const struct Focal_Curve timed = Focal_Curve_timed(10.0f, FOCAL_EASE_LINEAR);
    begin();
    ASSERT_EQ(fly(1, flight_from(timed, 0.0f, 0.0f, 10.0f)), 0);
    commit();
    draw();
    h.model.records[0].watch_armed = 255;
    h.presented.records[0].watch_armed = h.presented.records[0].watch_fired = 255;
    commit();
    EXPECT_EQ(h.watched, 0u);
    Focal_AnimationTable_watch(&h.model, 1, 20.0f, 30.0f);
    EXPECT_EQ(wanted(0)->watch_armed, 0);
    commit();
    EXPECT_EQ(h.watched, 1u);
    EXPECT_EQ(shown(0)->watch_fired, 0);
    /* A watch for an id the table does not hold does nothing. */
    Focal_AnimationTable_watch(&h.model, 9, 20.0f, 30.0f);
    Focal_AnimationTable_watch(&h.model, 0, 20.0f, 30.0f);
    commit();
    EXPECT_EQ(h.watched, 0u);
}

/* ---- Finishing, collecting, the value --------------------------------------------- */

UTEST(table_rules, a_flight_that_ends_is_reported_once)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    struct Focal_AnimationValue value;
    unsigned int frame;
    double rested;
    begin();
    ASSERT_EQ(fly(1, flight_from(spring, 320.0f, 0.0f, 0.0f)), 0);
    commit();
    for (frame = 0; shown(0)->phase != FOCAL_ANIMATION_REST && frame < 100; ++frame) {
        EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 0u);
        draw();
    }
    rested = h.now;
    /* At REST on the value the curve left it, with no velocity. */
    EXPECT_EQ(shown(0)->state.value, 0.0f);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(shown(0)->rest_ms, rested);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 1u);
    EXPECT_TRUE(h.step.notify);
    EXPECT_FALSE(h.step.moving);
    /* The bit waits for the commit, however many frames that takes. */
    draw();
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 1u);
    EXPECT_TRUE(h.step.notify);
    EXPECT_EQ(shown(0)->rest_ms, rested);
    commit();
    EXPECT_EQ(h.finished, 1u);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 0u);
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(value.value, 0.0f);
    EXPECT_EQ(value.rest_ms, rested);
    commit();
    EXPECT_EQ(h.finished, 0u);
    draw();
    EXPECT_FALSE(h.step.notify);
}

UTEST(table_rules, the_end_of_a_flight_since_replaced_is_dropped)
{
    const struct Focal_Curve timed = Focal_Curve_timed(10.0f, FOCAL_EASE_LINEAR);
    const struct Focal_Curve coast = Focal_Curve_decay(0.5f, 1.0f);
    struct Focal_Flight flight;
    begin();
    ASSERT_EQ(fly(1, flight_from(timed, 0.0f, 0.0f, 10.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(timed, 0.0f, 0.0f, 10.0f)), 1);
    Focal_AnimationTable_watch(&h.model, 1, -1.0f, 5.0f);
    commit();
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 3u);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 1u);
    /* The UI side has asked for another flight in the meantime: the old
     * one's end is not its business any more. The watch report is: it
     * follows the id. */
    flight = flight_to(coast, 0.0f);
    flight.flags = FOCAL_FLIGHT_SET_VELOCITY;
    flight.velocity = 1000.0f;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    EXPECT_EQ(h.finished, 2u);
    EXPECT_EQ(h.watched, 1u);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(0)->state.value, 10.0f);
    draw();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    commit();
    EXPECT_EQ(h.finished, 0u);
}

UTEST(table_rules, the_value_is_what_the_last_commit_saw)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct Focal_AnimationValue value;
    struct Focal_Flight flight;
    unsigned int frame;
    begin();
    memset(&value, 0, sizeof value);
    EXPECT_FALSE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_FALSE(Focal_AnimationTable_value(&h.model, 0, &value));
    flight = flight_from(spring, 300.0f, 0.0f, 0.0f);
    flight.flags |= FOCAL_FLIGHT_FOLLOWED;
    ASSERT_EQ(fly(1, flight), 0);
    commit();
    draw();
    commit();
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_MOVING);
    /* A followed flight asks for a UI step at every frame it moves; the
     * follower's commit then sees what that frame drew. */
    for (frame = 1; shown(0)->phase != FOCAL_ANIMATION_REST && frame < 200; ++frame) {
        const float before = value.value;
        draw();
        EXPECT_TRUE(h.step.notify);
        /* Not yet committed: still the frame before. */
        ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
        EXPECT_EQ(value.value, before);
        EXPECT_TRUE(value.value != shown(0)->state.value);
        commit();
        ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
        EXPECT_EQ(value.value, shown(0)->state.value);
        EXPECT_EQ(value.velocity, shown(0)->state.velocity);
        EXPECT_EQ(value.elapsed_ms, shown(0)->state.elapsed_ms);
        EXPECT_EQ(value.phase, shown(0)->phase);
        if (value.phase == FOCAL_ANIMATION_MOVING) {
            EXPECT_NEAR(value.elapsed_ms, (float)((frame + 1) * FRAME), 0.01f);
        }
    }
    EXPECT_TRUE(frame > 10);
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(value.rest_ms, h.now);
    EXPECT_EQ(value.value, 0.0f);
    /* At rest it is followed no longer. */
    draw();
    EXPECT_FALSE(h.step.notify);
}

UTEST(table_rules, a_started_flight_is_seen_waiting_at_its_starting_value_at_once)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    struct Focal_AnimationValue value;
    struct Focal_Flight flight;
    unsigned int frame;
    float velocity;
    double rested;
    begin();
    flight = flight_from(spring, 320.0f, -900.0f, 0.0f);
    flight.delay_ms = 30.0f;
    ASSERT_EQ(fly(1, flight), 0);
    /* The commit that starts it shows the UI side where it starts. */
    commit();
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(value.value, 320.0f);
    EXPECT_EQ(value.velocity, -900.0f);
    EXPECT_EQ(value.elapsed_ms, 0.0f);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_NONE);
    draw();
    commit();
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_WAITING);
    for (frame = 0; frame < 4; ++frame) draw();
    commit();
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_MOVING);
    EXPECT_TRUE(value.elapsed_ms > 40.0f);
    velocity = value.velocity;

    /* A new flight for the moving record, from a value: until its commit
     * the model has what the last commit saw; after it, the new start. */
    flight = flight_to(spring, 500.0f);
    flight.flags = FOCAL_FLIGHT_SET_VALUE;
    flight.value = 9.0f;
    ASSERT_EQ(fly(1, flight), 0);
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_MOVING);
    EXPECT_TRUE(value.value != 9.0f);
    commit();
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(value.value, 9.0f);
    EXPECT_EQ(value.velocity, velocity);
    EXPECT_EQ(value.elapsed_ms, 0.0f);
    EXPECT_EQ(wanted(0)->state.from, 9.0f);

    /* A flight for a record at rest: WAITING at once, not REST, with the
     * time it last came to rest still there. */
    for (frame = 0; shown(0)->phase != FOCAL_ANIMATION_REST && frame < 200; ++frame) draw();
    rested = h.now;
    commit();
    EXPECT_EQ(h.finished, 1u);
    draw();
    ASSERT_EQ(fly(1, flight_to(timed, 0.0f)), 0);
    commit();
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(value.value, 500.0f);
    EXPECT_EQ(value.velocity, 0.0f);
    EXPECT_EQ(value.rest_ms, rested);
}

UTEST(table_rules, continue_keeps_how_long_it_has_run_and_whether_it_has_turned)
{
    struct Focal_Curve bouncy = Focal_Curve_springBounce(0.36f, 0.30f, 0.0f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    struct Focal_AnimationRecord *poked = &h.presented.records[0];
    struct Focal_AnimationValue value;
    struct Focal_Flight flight;
    struct reference ref;
    unsigned int frame;
    float elapsed, position, velocity;
    begin();
    bouncy.limits = FOCAL_CURVE_REST_NORM;
    bouncy.rest_distance = 0.01f;
    /* Two records thrown away from their target: bouncy until they turn,
     * then settling without a bounce. A third on a TIMED curve. */
    ASSERT_EQ(fly(1, flight_from(bouncy, 0.0f, -900.0f, 100.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(bouncy, 0.0f, -900.0f, 100.0f)), 1);
    ASSERT_EQ(fly(3, flight_from(timed, 0.0f, 0.0f, 100.0f)), 2);
    commit();
    for (frame = 0; !shown(0)->state.turned && frame < 40; ++frame) draw();
    draw();
    ASSERT_EQ(shown(0)->state.turned, 1);
    ASSERT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    elapsed = shown(0)->state.elapsed_ms;
    position = shown(0)->state.value;
    velocity = shown(0)->state.velocity;
    EXPECT_TRUE(elapsed > 30.0f);
    EXPECT_TRUE(shown(2)->state.elapsed_ms > 30.0f);

    /* A new target for the motion under way, and a new flight to the same
     * target. */
    poked->state.stopped = 1;
    poked->on_then = 1;
    poked->held = 3;
    flight = flight_to(bouncy, 40.0f);
    flight.flags = FOCAL_FLIGHT_CONTINUE;
    ASSERT_EQ(fly(1, flight), 0);
    ASSERT_EQ(fly(2, flight_to(bouncy, 40.0f)), 1);
    flight = flight_to(timed, 40.0f);
    flight.flags = FOCAL_FLIGHT_CONTINUE;
    ASSERT_EQ(fly(3, flight), 2);
    commit();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(0)->state.turned, 1);
    EXPECT_EQ(shown(0)->state.elapsed_ms, elapsed);
    EXPECT_EQ(shown(0)->state.value, position);
    EXPECT_EQ(shown(0)->state.velocity, velocity);
    /* What a clamp stop, a continuation and held frames left is cleared
     * all the same. */
    EXPECT_EQ(shown(0)->state.stopped, 0);
    EXPECT_EQ(shown(0)->on_then, 0);
    EXPECT_EQ(shown(0)->held, 0);
    EXPECT_EQ(shown(1)->state.turned, 0);
    EXPECT_EQ(shown(1)->state.elapsed_ms, 0.0f);
    EXPECT_EQ(shown(1)->state.value, position);
    EXPECT_EQ(shown(1)->state.velocity, velocity);
    /* The UI side sees how long the motion has run. */
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &value));
    EXPECT_EQ(value.elapsed_ms, elapsed);
    /* A TIMED curve starts over, from where it is, CONTINUE or not. */
    EXPECT_EQ(shown(2)->state.elapsed_ms, 0.0f);
    EXPECT_EQ(shown(2)->state.from, shown(2)->state.value);
    EXPECT_TRUE(shown(2)->state.from > 10.0f);

    /* It steps on as the spring it had become: settling. The other is
     * bouncy again, and goes elsewhere. */
    ref = reference(bouncy, position, velocity, 40.0f, h.now);
    ref.state = shown(0)->state;
    for (frame = 0; frame < 6; ++frame) {
        draw();
        reference_to(&ref, h.now);
        expect_matches(utest_result, 0, &ref);
    }
    EXPECT_TRUE(ref.moving);
    EXPECT_NEAR(shown(0)->state.elapsed_ms, elapsed + (float)(6 * FRAME), 0.01f);
    EXPECT_TRUE(shown(0)->state.value != shown(1)->state.value);
}

/* ---- Stop --------------------------------------------------------------------------- */

UTEST(table, stop_leaves_both_tables_at_rest_on_the_shown_value)
{
    const struct Focal_Curve coast = Focal_Curve_decay(0.5f, 1.0f);
    struct Focal_AnimationValue seen;
    float value = -1.0f, velocity = -1.0f, shown_value, shown_velocity;
    uint16_t generation;
    unsigned int frame;
    double stopped_ms;
    begin();
    ASSERT_EQ(fly(1, flight_from(coast, 0.0f, 1000.0f, 0.0f)), 0);
    bind(1, binding(40, FOCAL_ANIMATE_BOUNDS_ORIGIN_Y, 0.0f, 1.0f));
    Focal_AnimationTable_watch(&h.model, 1, -50.0f, 30.0f);
    commit();
    for (frame = 0; frame < 4; ++frame) draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 1u);
    shown_value = shown(0)->state.value;
    shown_velocity = shown(0)->state.velocity;
    generation = shown(0)->generation;
    EXPECT_TRUE(shown_value > 60.0f);
    EXPECT_TRUE(shown_velocity > 900.0f);
    /* A flight asked for and not yet committed goes too. */
    ASSERT_EQ(fly(1, flight_to(coast, 0.0f)), 0);

    EXPECT_EQ(stop(1, &value, &velocity), 1);
    /* A finger catches the list at exactly what is shown. */
    EXPECT_EQ(value, shown_value);
    EXPECT_EQ(velocity, shown_velocity);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(0)->state.value, shown_value);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(wanted(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(wanted(0)->state.value, shown_value);
    EXPECT_EQ(wanted(0)->state.velocity, 0.0f);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_NONE);
    /* It came to rest when it was stopped, in both tables. */
    EXPECT_EQ(shown(0)->rest_ms, h.now + STOP_AFTER_MS);
    EXPECT_EQ(wanted(0)->rest_ms, h.now + STOP_AFTER_MS);
    EXPECT_TRUE(shown(0)->generation != generation);
    EXPECT_TRUE(shown(0)->generation != (uint16_t)(generation + 1));
    EXPECT_EQ(shown(0)->generation, wanted(0)->generation);
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &seen));
    EXPECT_EQ(seen.value, shown_value);
    EXPECT_EQ(seen.phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(seen.rest_ms, h.now + STOP_AFTER_MS);
    stopped_ms = seen.rest_ms;

    /* Nothing of the stopped flight is collected later, except the watch
     * report; nothing is written; nothing moves. */
    commit();
    EXPECT_EQ(h.finished, 0u);
    EXPECT_EQ(h.watched, 1u);
    EXPECT_EQ(h.released_count, 0u);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(wanted(0)->rest_ms, stopped_ms);
    draw();
    EXPECT_EQ(h.write_count, 0u);
    EXPECT_FALSE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_FALSE(h.step.notify);
    EXPECT_EQ(shown(0)->state.value, shown_value);
    commit();
    EXPECT_EQ(h.finished, 0u);
    EXPECT_EQ(h.watched, 0u);

    /* The outputs are optional, and an id the model does not hold is not
     * stopped. */
    EXPECT_EQ(stop(1, 0, 0), 1);
    EXPECT_EQ(shown(0)->rest_ms, h.now + STOP_AFTER_MS);
    value = velocity = -1.0f;
    EXPECT_EQ(stop(2, &value, &velocity), 0);
    EXPECT_EQ(stop(0, &value, &velocity), 0);
    EXPECT_EQ(value, -1.0f);
    EXPECT_EQ(velocity, -1.0f);
}

UTEST(table_rules, stop_drops_a_requested_flight_and_keeps_a_removal_mark)
{
    const struct Focal_Curve coast = Focal_Curve_decay(0.5f, 1.0f);
    float value, velocity;
    begin();
    ASSERT_EQ(fly(1, flight_from(coast, 0.0f, 1000.0f, 0.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(coast, 0.0f, 1000.0f, 0.0f)), 1);
    bind(2, binding(40, FOCAL_ANIMATE_BOUNDS_ORIGIN_Y, 0.0f, 1.0f));
    commit();
    draw();
    draw();
    /* One has a flight asked for, the other is marked for removal. */
    ASSERT_EQ(fly(1, flight_to(coast, 0.0f)), 0);
    Focal_AnimationTable_remove(&h.model, 2);
    EXPECT_EQ(stop(1, &value, &velocity), 1);
    EXPECT_EQ(stop(2, &value, &velocity), 1);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_NONE);
    EXPECT_EQ(wanted(1)->request, FOCAL_REQUEST_REMOVE);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_REST);
    /* The stopped flight stays stopped; the removed record goes, and at
     * rest it has no layer to hand back. */
    commit();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(0)->id, 1u);
    EXPECT_TRUE(is_zero(shown(1)));
    EXPECT_TRUE(is_zero(wanted(1)));
    EXPECT_EQ(h.released_count, 0u);
    EXPECT_EQ(h.model.binding_count, 0);
    /* Its slot is free again. */
    EXPECT_EQ(fly(3, flight_from(coast, 0.0f, 1000.0f, 0.0f)), 1);
}

UTEST(table, a_flight_that_ended_and_was_then_stopped_is_not_reported)
{
    const struct Focal_Curve timed = Focal_Curve_timed(10.0f, FOCAL_EASE_LINEAR);
    float value, velocity;
    begin();
    ASSERT_EQ(fly(1, flight_from(timed, 0.0f, 0.0f, 10.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(timed, 0.0f, 0.0f, 10.0f)), 1);
    commit();
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 3u);
    EXPECT_EQ(stop(1, &value, &velocity), 1);
    EXPECT_EQ(value, 10.0f);
    EXPECT_EQ(velocity, 0.0f);
    commit();
    EXPECT_EQ(h.finished, 2u);
}

UTEST(table, stop_before_the_first_commit_rests_the_model_on_the_starting_value)
{
    const struct Focal_Curve spring = rested_spring(18.2574f);
    const struct Focal_Curve timed = Focal_Curve_timed(200.0f, FOCAL_EASE_LINEAR);
    struct Focal_AnimationValue seen;
    struct reference ref;
    float value = -1.0f, velocity = -1.0f;
    double stopped_ms;
    begin();
    ASSERT_EQ(fly(1, flight_from(spring, 320.0f, -900.0f, 0.0f)), 0);
    ASSERT_EQ(fly(2, flight_from(timed, 40.0f, -900.0f, 0.0f)), 1);
    stopped_ms = h.now + STOP_AFTER_MS;
    EXPECT_EQ(stop(1, &value, &velocity), 1);
    EXPECT_EQ(value, 320.0f);
    EXPECT_EQ(velocity, -900.0f);
    EXPECT_EQ(wanted(0)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(wanted(0)->state.value, 320.0f);
    EXPECT_EQ(wanted(0)->state.velocity, 0.0f);
    EXPECT_EQ(wanted(0)->rest_ms, stopped_ms);
    EXPECT_EQ(wanted(0)->request, FOCAL_REQUEST_NONE);
    EXPECT_EQ(wanted(0)->id, 1u);
    /* A TIMED flight starts with no velocity. */
    EXPECT_EQ(stop(2, &value, &velocity), 1);
    EXPECT_EQ(value, 40.0f);
    EXPECT_EQ(velocity, 0.0f);
    /* The presented table never hears of either flight. */
    EXPECT_TRUE(is_zero(shown(0)));
    commit();
    EXPECT_TRUE(is_zero(shown(0)));
    EXPECT_TRUE(is_zero(shown(1)));
    EXPECT_EQ(h.finished, 0u);
    draw();
    EXPECT_FALSE(h.step.moving);
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &seen));
    EXPECT_EQ(seen.value, 320.0f);
    EXPECT_EQ(seen.phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(seen.rest_ms, stopped_ms);
    /* Stopped again, it is still where the first stop left it. */
    EXPECT_EQ(stop(1, &value, &velocity), 1);
    EXPECT_EQ(value, 320.0f);
    EXPECT_EQ(velocity, 0.0f);
    stopped_ms = wanted(0)->rest_ms;
    EXPECT_TRUE(stopped_ms > 0.0);

    /* The flight that follows needs no SET_VALUE: the model holds the id,
     * and the presented record starts from where the stop left it. */
    EXPECT_EQ(fly(1, flight_to(spring, 0.0f)), 0);
    commit();
    EXPECT_EQ(shown(0)->id, 1u);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(0)->state.value, 320.0f);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(shown(0)->rest_ms, stopped_ms);
    EXPECT_TRUE(is_zero(shown(1)));
    ref = reference(spring, 320.0f, 0.0f, 0.0f, h.now);
    draw();
    /* The stop's rest time holds until this flight rests. */
    commit();
    ASSERT_TRUE(Focal_AnimationTable_value(&h.model, 1, &seen));
    EXPECT_EQ(seen.rest_ms, stopped_ms);
    reference_to(&ref, h.now);
    expect_matches(utest_result, 0, &ref);
    EXPECT_TRUE(shown(0)->state.value < 320.0f && shown(0)->state.value > 250.0f);
}

/* ---- Removing ----------------------------------------------------------------------- */

UTEST(table, a_slot_removed_and_reused_starts_from_a_zeroed_record)
{
    const struct Focal_Curve bouncy = fluid_spring(0.3f, 0.4f, 0.01f);
    const struct Focal_Curve timed = Focal_Curve_timed(40.0f, FOCAL_EASE_LINEAR);
    struct Focal_Flight flight;
    unsigned int frame;
    begin();
    /* A record with everything a later one must not inherit: a velocity, a
     * turn, held frames, a watch that fired and was armed again, bindings,
     * an unreported watch bit. */
    flight = flight_from(bouncy, 0.0f, 3000.0f, 100.0f);
    flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    flight.hold_frames = 2;
    ASSERT_EQ(fly(5, flight), 0);
    bind(5, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    bind(5, binding(41, FOCAL_ANIMATE_POSITION_Y, 0.0f, 1.0f));
    Focal_AnimationTable_watch(&h.model, 5, -1.0f, 50.0f);
    commit();
    for (frame = 0; !shown(0)->state.turned && frame < 40; ++frame) draw();
    EXPECT_EQ(shown(0)->state.turned, 1);
    EXPECT_EQ(shown(0)->held, 2);
    commit();
    EXPECT_EQ(h.watched, 1u);
    Focal_AnimationTable_watch(&h.model, 5, -1.0f, 50.0f);
    commit();
    draw();
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 1u);
    EXPECT_EQ(shown(0)->watch_armed, 2);

    Focal_AnimationTable_remove(&h.model, 5);
    commit();
    /* Removed mid-flight: its layers go back to the layer commit. Its
     * unreported watch bit goes with it: the slot is free now. */
    ASSERT_EQ(h.released_count, 2u);
    EXPECT_EQ(h.released[0], 40u);
    EXPECT_EQ(h.released[1], 41u);
    EXPECT_EQ(h.watched, 0u);
    EXPECT_EQ(h.finished, 0u);
    EXPECT_TRUE(is_zero(wanted(0)));
    EXPECT_TRUE(is_zero(shown(0)));
    EXPECT_EQ(h.model.binding_count, 0);
    EXPECT_EQ(h.presented.binding_count, 0);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
    draw();
    EXPECT_EQ(h.write_count, 0u);
    EXPECT_FALSE(h.step.moving);
    EXPECT_FALSE(h.step.notify);

    /* Another id takes the slot. */
    ASSERT_EQ(fly(6, flight_from(timed, 3.0f, 0.0f, 7.0f)), 0);
    commit();
    EXPECT_EQ(shown(0)->id, 6u);
    EXPECT_EQ(shown(0)->state.value, 3.0f);
    EXPECT_EQ(shown(0)->state.velocity, 0.0f);
    EXPECT_EQ(shown(0)->state.turned, 0);
    EXPECT_EQ(shown(0)->held, 0);
    EXPECT_EQ(shown(0)->watch_armed, 0);
    EXPECT_EQ(shown(0)->watch_fired, 0);
    EXPECT_EQ(shown(0)->rest_ms, 0.0);
    EXPECT_EQ(h.finished, 0u);
    EXPECT_EQ(h.watched, 0u);
    /* It collects its own end, and nothing else. */
    for (frame = 0; shown(0)->phase != FOCAL_ANIMATION_REST && frame < 10; ++frame) {
        draw();
        EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
        EXPECT_EQ(h.write_count, 0u);
    }
    EXPECT_EQ(frame, 3u);
    commit();
    EXPECT_EQ(h.finished, 1u);
    EXPECT_EQ(h.watched, 0u);
    EXPECT_EQ(h.released_count, 0u);
}

UTEST(table_rules, a_slot_marked_for_removal_reports_nothing)
{
    const struct Focal_Curve timed = Focal_Curve_timed(10.0f, FOCAL_EASE_LINEAR);
    unsigned int i;
    begin();
    /* Three records end and leave their watched ranges in one step. */
    for (i = 0; i < 3; ++i) {
        ASSERT_EQ(fly(1 + i, flight_from(timed, 0.0f, 0.0f, 10.0f)), (int)i);
        Focal_AnimationTable_watch(&h.model, 1 + i, -1.0f, 5.0f);
    }
    commit();
    draw();
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 7u);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 7u);
    /* One is removed before the commit hears of it; one is removed and
     * flown again, which is no removal. */
    Focal_AnimationTable_remove(&h.model, 2);
    Focal_AnimationTable_remove(&h.model, 3);
    ASSERT_EQ(fly(3, flight_to(timed, 20.0f)), 2);
    commit();
    /* The removed slot's bits are returned by no commit: the slot is free
     * once this one returns. The reflown record's old flight ended unheard,
     * as any replaced flight does; its watch report follows the id. */
    EXPECT_EQ(h.finished, 1u);
    EXPECT_EQ(h.watched, 5u);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_FINISHED), 0u);
    EXPECT_EQ(marked(&h.presented, FOCAL_RECORD_WATCHED), 0u);
    EXPECT_TRUE(is_zero(shown(1)));
    commit();
    EXPECT_EQ(h.finished, 0u);
    EXPECT_EQ(h.watched, 0u);
    /* A watch armed and a removal in one commit: nothing to report, at
     * rest or not. */
    Focal_AnimationTable_watch(&h.model, 1, 20.0f, 30.0f);
    Focal_AnimationTable_remove(&h.model, 1);
    commit();
    EXPECT_EQ(h.watched, 0u);
    EXPECT_TRUE(is_zero(shown(0)));
}

UTEST(table, remove_then_fly_before_a_commit_keeps_the_slot_the_bindings_and_the_motion)
{
    const struct Focal_Curve spring = rested_spring(10.9096f);
    struct reference ref;
    unsigned int frame;
    float value, velocity;
    begin();
    ASSERT_EQ(fly(8, flight_from(spring, 300.0f, 0.0f, 0.0f)), 0);
    ASSERT_EQ(fly(9, flight_from(spring, 300.0f, 0.0f, 0.0f)), 1);
    bind(9, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    Focal_AnimationTable_watch(&h.model, 9, -1000.0f, 1000.0f);
    commit();
    for (frame = 0; frame < 4; ++frame) draw();
    value = shown(1)->state.value;
    velocity = shown(1)->state.velocity;
    Focal_AnimationTable_remove(&h.model, 9);
    EXPECT_EQ(wanted(1)->request, FOCAL_REQUEST_REMOVE);
    /* The mark turns back into a flight, in the same slot. */
    EXPECT_EQ(fly(9, flight_to(spring, 0.0f)), 1);
    EXPECT_EQ(wanted(1)->request, FOCAL_REQUEST_FLY);
    EXPECT_EQ(h.model.binding_count, 1);
    commit();
    EXPECT_EQ(h.released_count, 0u);
    EXPECT_EQ(shown(1)->id, 9u);
    EXPECT_EQ(h.presented.binding_count, 1);
    EXPECT_EQ(shown(1)->watch_armed, 1);
    EXPECT_EQ(shown(1)->state.value, value);
    EXPECT_EQ(shown(1)->state.velocity, velocity);
    ref = reference(spring, value, velocity, 0.0f, h.now);
    for (frame = 0; frame < 4; ++frame) {
        draw();
        reference_to(&ref, h.now);
        expect_matches(utest_result, 1, &ref);
        ASSERT_EQ(h.write_count, 1u);
        EXPECT_EQ(h.writes[0].value, ref.state.value);
    }
}

/* ---- What the step returns ------------------------------------------------------------ */

UTEST(table, what_the_step_returns)
{
    const struct Focal_Curve timed = Focal_Curve_timed(30.0f, FOCAL_EASE_LINEAR);
    struct Focal_Flight flight;
    double later, sooner;
    begin();
    /* Nothing in the table. */
    draw();
    EXPECT_FALSE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_FALSE(h.step.notify);
    EXPECT_EQ(h.step.wake_ms, 0.0);

    /* Two flights that start later: the draw is wanted at the earlier
     * start, not every refresh. */
    later = h.now + 200.0;
    sooner = h.now + 55.0 + (double)5.0f;
    flight = flight_from(timed, 0.0f, 0.0f, 10.0f);
    flight.start_ms = later;
    ASSERT_EQ(fly(1, flight), 0);
    flight.start_ms = h.now + 55.0;
    flight.delay_ms = 5.0f;
    flight.flags |= FOCAL_FLIGHT_FOLLOWED;
    ASSERT_EQ(fly(2, flight), 1);
    commit();
    draw();
    EXPECT_FALSE(h.step.moving);
    EXPECT_TRUE(h.step.waiting);
    EXPECT_EQ(h.step.wake_ms, sooner);
    /* A flight that waits is not followed yet. */
    EXPECT_FALSE(h.step.notify);

    /* A flight held at presentation wants every refresh, at each held
     * frame, the last one included. */
    flight = flight_from(Focal_Curve_timed(40.0f, FOCAL_EASE_LINEAR), 0.0f, 0.0f, 10.0f);
    flight.flags |= FOCAL_FLIGHT_AT_PRESENTATION;
    flight.hold_frames = 2;
    ASSERT_EQ(fly(3, flight), 2);
    commit();
    draw();
    EXPECT_EQ(shown(2)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(2)->zero_taken, 0);
    EXPECT_TRUE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_EQ(h.step.wake_ms, 0.0);
    EXPECT_FALSE(h.step.notify);
    draw();
    EXPECT_EQ(shown(2)->phase, FOCAL_ANIMATION_WAITING);
    EXPECT_EQ(shown(2)->zero_taken, 1);
    EXPECT_TRUE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_EQ(h.step.wake_ms, 0.0);
    EXPECT_FALSE(h.step.notify);

    /* So does one that moves. The followed one starts too: a UI step at
     * every frame it moves. */
    draw_at(sooner + 1.0);
    EXPECT_EQ(shown(2)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_TRUE(h.step.moving);
    EXPECT_TRUE(h.step.notify);
    commit();
    draw();
    EXPECT_TRUE(h.step.notify);
    commit();
    EXPECT_EQ(h.finished, 0u);

    /* Both end; the last flight still waits. The ends ask for a UI step
     * until the commit hears them. */
    draw_at(sooner + 40.0);
    EXPECT_EQ(shown(1)->phase, FOCAL_ANIMATION_REST);
    EXPECT_EQ(shown(2)->phase, FOCAL_ANIMATION_REST);
    EXPECT_FALSE(h.step.moving);
    EXPECT_TRUE(h.step.waiting);
    EXPECT_EQ(h.step.wake_ms, later);
    EXPECT_TRUE(h.step.notify);
    draw();
    EXPECT_TRUE(h.step.notify);
    commit();
    EXPECT_EQ(h.finished, 6u);
    draw();
    EXPECT_FALSE(h.step.notify);
    EXPECT_TRUE(h.step.waiting);

    /* The step at its start time starts it. */
    draw_at(later);
    EXPECT_EQ(shown(0)->phase, FOCAL_ANIMATION_MOVING);
    EXPECT_EQ(shown(0)->state.value, 0.0f);
    EXPECT_TRUE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    draw_at(later + 40.0);
    EXPECT_FALSE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_TRUE(h.step.notify);
    commit();
    EXPECT_EQ(h.finished, 1u);
    draw();
    EXPECT_FALSE(h.step.moving);
    EXPECT_FALSE(h.step.waiting);
    EXPECT_FALSE(h.step.notify);
    EXPECT_EQ(h.step.wake_ms, 0.0);
}

UTEST(table_rules, the_callbacks_and_outputs_are_optional)
{
    const struct Focal_Curve timed = Focal_Curve_timed(30.0f, FOCAL_EASE_LINEAR);
    struct Focal_AnimationStep step;
    begin();
    ASSERT_EQ(fly(1, flight_from(timed, 0.0f, 0.0f, 10.0f)), 0);
    bind(1, binding(40, FOCAL_ANIMATE_POSITION_X, 0.0f, 1.0f));
    EXPECT_EQ(Focal_AnimationTable_commit(&h.presented, &h.model, 0, 0), 0);
    step = Focal_AnimationTable_step(&h.presented, h.now + 10.0, 0, 0);
    EXPECT_TRUE(step.moving);
    Focal_AnimationTable_unbind(&h.model, 1);
    EXPECT_EQ(Focal_AnimationTable_commit(&h.presented, &h.model, 0, 0), 0);
    EXPECT_EQ(h.presented.binding_count, 0);
    step = Focal_AnimationTable_step(&h.presented, h.now + 40.0, 0, 0);
    EXPECT_FALSE(step.moving);
    EXPECT_TRUE(step.notify);
}

/* ---- Sizes ------------------------------------------------------------------------------ */

UTEST(table_rules, sizes)
{
    /* MOTION.md's limits are for the 32-bit ARM targets, where table.c
     * asserts them as it compiles. A record holds two curves, each with one
     * pointer, so a host with wider pointers has that much more. */
    const size_t growth = 2u * (sizeof(void *) - 4u);
    EXPECT_LE(sizeof(struct Focal_AnimationRecord), 256u + growth);
    EXPECT_EQ(sizeof(struct Focal_AnimationBinding), 24u);
}

UTEST_MAIN()
