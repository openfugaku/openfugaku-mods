/* Host checks for the finger tracker: the velocity filter, the report ring,
 * the presented value, prediction and the rubber band. */
#include "focal_tracker.h"

#include "utest.h"

#define TICKS_PER_SECOND 3000000.0f /* the 3 MHz input clock */
#define MS 3000u                    /* ticks */
#define WEIGHT 0.25f

static void add(struct Focal_Tracker *tracker, float value, uint32_t time)
{
    Focal_Tracker_add(tracker, value, time, (double)time / 3000.0, TICKS_PER_SECOND, WEIGHT);
}

UTEST(tracker, begins_empty)
{
    struct Focal_Tracker tracker;
    tracker.count = 5;
    tracker.returned = 3;
    tracker.has_instant = 1;
    tracker.velocity = tracker.instant = 99.0f;
    Focal_Tracker_begin(&tracker);
    EXPECT_EQ(tracker.count, 0);
    EXPECT_EQ(tracker.has_instant, 0);
    EXPECT_EQ(tracker.returned, 0);
    EXPECT_EQ(Focal_Tracker_velocity(&tracker), 0.0f);
    EXPECT_EQ(Focal_Tracker_predicted(&tracker, 100u, 100u), 0.0f);
}

UTEST(tracker, velocity_weights_the_previous_instantaneous_velocity)
{
    struct Focal_Tracker tracker;
    Focal_Tracker_begin(&tracker);
    add(&tracker, 100.0f, 10u * MS);
    EXPECT_EQ(Focal_Tracker_velocity(&tracker), 0.0f);
    /* The first interval has no previous velocity: the instantaneous one. */
    add(&tracker, 108.0f, 18u * MS); /* 8 px in 8 ms: 1000 px/s */
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 1000.0f, 1e-2f);
    add(&tracker, 124.0f, 26u * MS); /* 2000 px/s */
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 0.25f * 1000.0f + 0.75f * 2000.0f, 1e-2f);
    /* The previous instantaneous velocity (2000), not the filtered 1750. */
    add(&tracker, 128.0f, 34u * MS); /* 500 px/s */
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 0.25f * 2000.0f + 0.75f * 500.0f, 1e-2f);
    /* A stationary report counts. */
    add(&tracker, 128.0f, 42u * MS);
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 0.25f * 500.0f, 1e-2f);
    EXPECT_EQ(tracker.count, 5);
    EXPECT_EQ(tracker.value[4], 128.0f);
    EXPECT_EQ(tracker.time[0], 10u * MS);
    EXPECT_EQ(tracker.delivered_ms[1], 18.0);
}

UTEST(tracker, a_report_no_later_than_the_last_changes_no_velocity)
{
    struct Focal_Tracker tracker;
    Focal_Tracker_begin(&tracker);
    add(&tracker, 100.0f, 10u * MS);
    add(&tracker, 108.0f, 18u * MS);
    add(&tracker, 300.0f, 18u * MS); /* the same input time */
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 1000.0f, 1e-2f);
    EXPECT_EQ(tracker.count, 3);
    EXPECT_EQ(tracker.value[2], 300.0f);
    add(&tracker, 300.0f, 17u * MS); /* earlier */
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 1000.0f, 1e-2f);
    /* The input clock wraps: 4 ms across the wrap is 4 ms. */
    Focal_Tracker_begin(&tracker);
    add(&tracker, 0.0f, 0xffffffffu - 2u * MS + 1u);
    add(&tracker, 4.0f, 2u * MS);
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 1000.0f, 1e-2f);
}

UTEST(tracker, keeps_the_eight_newest_reports)
{
    struct Focal_Tracker tracker;
    unsigned int i;
    Focal_Tracker_begin(&tracker);
    for (i = 0; i < 11; ++i) add(&tracker, (float)i, (10u + i) * MS);
    EXPECT_EQ(tracker.count, 8);
    for (i = 0; i < 8; ++i) {
        EXPECT_EQ(tracker.value[i], (float)(i + 3u));
        EXPECT_EQ(tracker.time[i], (13u + i) * MS);
        EXPECT_EQ(tracker.delivered_ms[i], (double)(13u + i));
    }
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 1000.0f, 1e-2f);
}

/* A report delivered at `delivered_ms` on the frame clock. */
static void deliver(struct Focal_Tracker *tracker, float value, double delivered_ms)
{
    Focal_Tracker_add(tracker, value, (uint32_t)(delivered_ms * 3000.0), delivered_ms,
                      TICKS_PER_SECOND, WEIGHT);
}

UTEST(tracker, presents_nothing_before_a_report_qualifies)
{
    struct Focal_Tracker tracker;
    float value = -7.0f;
    Focal_Tracker_begin(&tracker);
    EXPECT_FALSE(Focal_Tracker_pending(&tracker));
    EXPECT_FALSE(Focal_Tracker_presented(&tracker, 1000.0, 2.0f, &value));
    EXPECT_EQ(value, -7.0f);
    deliver(&tracker, 100.0f, 1000.0);
    EXPECT_TRUE(Focal_Tracker_pending(&tracker));
    /* 1.9 ms after its delivery is not yet 2 ms: the owner keeps showing
     * what it shows. */
    EXPECT_FALSE(Focal_Tracker_presented(&tracker, 1001.9, 2.0f, &value));
    EXPECT_EQ(value, -7.0f);
    EXPECT_TRUE(Focal_Tracker_pending(&tracker));
    EXPECT_EQ(tracker.returned, 0);
    /* At exactly its age it qualifies. */
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1002.0, 2.0f, &value));
    EXPECT_EQ(value, 100.0f);
    EXPECT_FALSE(Focal_Tracker_pending(&tracker));
    EXPECT_EQ(tracker.returned, 1);
}

UTEST(tracker, is_due_when_its_oldest_pending_report_qualifies)
{
    struct Focal_Tracker tracker;
    double due = -1.0;
    float value = 0.0f;
    Focal_Tracker_begin(&tracker);
    EXPECT_FALSE(Focal_Tracker_due(&tracker, 2.0f, &due));
    EXPECT_EQ(due, -1.0);
    deliver(&tracker, 100.0f, 1000.0);
    deliver(&tracker, 110.0f, 1008.5);
    EXPECT_TRUE(Focal_Tracker_due(&tracker, 2.0f, &due));
    EXPECT_EQ(due, 1002.0);
    /* Shown at that time, the next report is due 2 ms after its delivery. */
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, due, 2.0f, &value));
    EXPECT_EQ(value, 100.0f);
    EXPECT_TRUE(Focal_Tracker_due(&tracker, 2.0f, &due));
    EXPECT_EQ(due, 1010.5);
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, due, 2.0f, &value));
    EXPECT_EQ(value, 110.0f);
    EXPECT_FALSE(Focal_Tracker_due(&tracker, 2.0f, &due));
}

UTEST(tracker, presents_the_newest_report_old_enough_and_never_goes_back)
{
    struct Focal_Tracker tracker;
    float value = -7.0f;
    Focal_Tracker_begin(&tracker);
    deliver(&tracker, 100.0f, 1000.0);
    deliver(&tracker, 110.0f, 1004.0);
    deliver(&tracker, 120.0f, 1008.0);
    deliver(&tracker, 130.0f, 1012.0);
    /* At 1011: the reports of 1000, 1004 and 1008 are 2 ms old; the newest
     * of them is shown and the older two are passed. */
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1011.0, 2.0f, &value));
    EXPECT_EQ(value, 120.0f);
    EXPECT_EQ(tracker.returned, 3);
    EXPECT_TRUE(Focal_Tracker_pending(&tracker));
    /* No newer report qualifies: the one returned last, again. */
    value = -7.0f;
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1013.0, 2.0f, &value));
    EXPECT_EQ(value, 120.0f);
    /* An earlier frame time does not go back to an older report. */
    value = -7.0f;
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1003.0, 2.0f, &value));
    EXPECT_EQ(value, 120.0f);
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1014.0, 2.0f, &value));
    EXPECT_EQ(value, 130.0f);
    EXPECT_FALSE(Focal_Tracker_pending(&tracker));
    /* A different age: 6 ms behind. */
    deliver(&tracker, 140.0f, 1016.0);
    deliver(&tracker, 150.0f, 1020.0);
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1023.0, 6.0f, &value));
    EXPECT_EQ(value, 140.0f);
    EXPECT_TRUE(Focal_Tracker_pending(&tracker));
    /* The velocity and the prediction read the newest reports, presented or
     * not. */
    EXPECT_NEAR(Focal_Tracker_velocity(&tracker), 2500.0f, 0.5f);
    EXPECT_NEAR(Focal_Tracker_predicted(&tracker, 1022u * MS, 8u * MS), 155.0f, 1e-3f);
}

UTEST(tracker, keeps_the_report_it_presented_while_newer_ones_arrive)
{
    struct Focal_Tracker tracker;
    float value = -7.0f;
    unsigned int i;
    Focal_Tracker_begin(&tracker);
    deliver(&tracker, 100.0f, 1000.0);
    deliver(&tracker, 101.0f, 1001.0);
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1002.5, 2.0f, &value));
    EXPECT_EQ(value, 100.0f);
    EXPECT_EQ(tracker.returned, 1);
    /* Ten more reports before the next frame: the ring holds eight, and the
     * one presented is not the one dropped. */
    for (i = 0; i < 10; ++i) deliver(&tracker, 102.0f + (float)i, 1002.6 + 0.1 * (double)i);
    EXPECT_EQ(tracker.count, 8);
    EXPECT_EQ(tracker.returned, 1);
    EXPECT_EQ(tracker.value[0], 100.0f);
    EXPECT_EQ(tracker.value[1], 105.0f);
    EXPECT_EQ(tracker.value[7], 111.0f);
    value = -7.0f;
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1002.7, 2.0f, &value));
    EXPECT_EQ(value, 100.0f);
    EXPECT_TRUE(Focal_Tracker_pending(&tracker));
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1010.0, 2.0f, &value));
    EXPECT_EQ(value, 111.0f);
    EXPECT_EQ(tracker.returned, 8);
    /* With every report presented a new one drops the oldest. */
    deliver(&tracker, 112.0f, 1011.0);
    EXPECT_EQ(tracker.returned, 7);
    EXPECT_EQ(tracker.value[0], 105.0f);
    value = -7.0f;
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1011.5, 2.0f, &value));
    EXPECT_EQ(value, 111.0f);

    /* Before anything is presented the oldest report is the one dropped. */
    Focal_Tracker_begin(&tracker);
    for (i = 0; i < 10; ++i) deliver(&tracker, (float)i, 2000.0 + 0.1 * (double)i);
    EXPECT_EQ(tracker.returned, 0);
    EXPECT_EQ(tracker.value[0], 2.0f);
    EXPECT_FALSE(Focal_Tracker_presented(&tracker, 2001.0, 2.0f, &value));
}

UTEST(tracker, presents_across_the_frame_clocks_wrap)
{
    struct Focal_Tracker tracker;
    float value = -7.0f;
    Focal_Tracker_begin(&tracker);
    Focal_Tracker_add(&tracker, 100.0f, 5u * MS, 4294967294.0, TICKS_PER_SECOND, WEIGHT);
    /* 4294967294 to 1 is 3 ms. */
    EXPECT_FALSE(Focal_Tracker_presented(&tracker, 4294967295.5, 2.0f, &value));
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 1.0, 2.0f, &value));
    EXPECT_EQ(value, 100.0f);
    /* A report delivered after the frame's time has a negative age. */
    Focal_Tracker_add(&tracker, 110.0f, 9u * MS, 3.0, TICKS_PER_SECOND, WEIGHT);
    EXPECT_TRUE(Focal_Tracker_presented(&tracker, 4294967295.0, 2.0f, &value));
    EXPECT_EQ(value, 100.0f);
}

UTEST(tracker, predicts_from_the_two_newest_reports)
{
    struct Focal_Tracker tracker;
    Focal_Tracker_begin(&tracker);
    add(&tracker, 100.0f, 10u * MS);
    /* Fewer than two: the newest. */
    EXPECT_EQ(Focal_Tracker_predicted(&tracker, 30u * MS, 8u * MS), 100.0f);
    add(&tracker, 90.0f, 14u * MS);
    add(&tracker, 108.0f, 18u * MS);
    add(&tracker, 124.0f, 26u * MS); /* 2 px/ms over the last 8 ms */
    EXPECT_NEAR(Focal_Tracker_predicted(&tracker, 29u * MS, 8u * MS), 130.0f, 1e-4f);
    /* By at most cap_ticks. */
    EXPECT_NEAR(Focal_Tracker_predicted(&tracker, 60u * MS, 8u * MS), 140.0f, 1e-4f);
    EXPECT_NEAR(Focal_Tracker_predicted(&tracker, 60u * MS, 0u), 124.0f, 1e-4f);
    /* A time not after the newest report: the newest. */
    EXPECT_EQ(Focal_Tracker_predicted(&tracker, 26u * MS, 8u * MS), 124.0f);
    EXPECT_EQ(Focal_Tracker_predicted(&tracker, 20u * MS, 8u * MS), 124.0f);
    /* Two reports sharing a time have no slope. */
    add(&tracker, 150.0f, 26u * MS);
    EXPECT_EQ(Focal_Tracker_predicted(&tracker, 29u * MS, 8u * MS), 150.0f);
}

UTEST(tracker, rubber_band)
{
    /* d * c * L / (L + c * d) */
    EXPECT_NEAR(Focal_rubberBand(100.0f, 400.0f, 0.55f), 100.0f * 0.55f * 400.0f / 455.0f, 1e-4f);
    EXPECT_EQ(Focal_rubberBand(0.0f, 400.0f, 0.55f), 0.0f);
    /* It approaches the length and never reaches it. */
    EXPECT_TRUE(Focal_rubberBand(1e6f, 400.0f, 0.55f) < 400.0f);
    EXPECT_TRUE(Focal_rubberBand(1e6f, 400.0f, 0.55f) > 399.0f);
    EXPECT_EQ(Focal_rubberBand(0.0f, 0.0f, 0.55f), 0.0f);
}

UTEST(tracker, size)
{
    /* The same layout on the 32-bit ARM targets: no pointer in it. */
    EXPECT_EQ(sizeof(struct Focal_Tracker), 144u);
}

UTEST_MAIN()
