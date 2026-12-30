#include "focal_scroll_physics.h"
#include "focal_scroll_sample.h"

#include <assert.h>
#include <stdio.h>

#include "utest.h"

static int *check_result;

static void fail_check(void)
{
    int *utest_result = check_result;
    ASSERT_TRUE(0);
}

static unsigned int now;

static int near(float actual, float expected, float tolerance)
{
    return actual > expected - tolerance && actual < expected + tolerance;
}

static void run(struct Focal_ScrollPhysics *view, unsigned int ms)
{
    unsigned int end = now + ms;
    while (now < end) {
        now += 16u;
        (void)Focal_ScrollSample_advance(view, now);
    }
}

static float settle(struct Focal_ScrollPhysics *view, float *low, float *high)
{
    unsigned int frames = 0;
    *low = *high = view->offset;
    while (Focal_ScrollPhysics_moving(view)) {
        now += 16u;
        (void)Focal_ScrollSample_advance(view, now);
        if (view->offset < *low) *low = view->offset;
        if (view->offset > *high) *high = view->offset;
        if (++frames >= 200u) {
            fail_check();
            break;
        }
    }
    return view->offset;
}

/* A fling's projection is where it comes to rest: the decay's closed form
 * the table steps (MOTION.md, "Continuous against today's discrete sums";
 * the 1 ms sum it replaced travels 0.1% less). */
UTEST(scroll_view, fling_projection_is_where_the_fling_rests)
{
    check_result = utest_result;
    const float velocities[] = {
        -6000.0f, -3000.0f, -1000.0f, -100.0f, -20.0f,
        20.0f, 100.0f, 1000.0f, 3000.0f, 6000.0f,
    };
    unsigned int i;
    for (i = 0; i < sizeof velocities / sizeof velocities[0]; ++i) {
        struct Focal_ScrollPhysics view;
        float expected;
        double ms = 1000.0;
        int frames = 0;
        Focal_ScrollPhysics_reset(&view, 5000.0f, 1000.0f, 101000.0f);
        Focal_ScrollPhysics_follow(&view, 0.0f);
        /* The release takes the finger's velocity, opposite the content's. */
        Focal_ScrollPhysics_release(&view, -velocities[i]);
        ASSERT_TRUE(view.phase == FOCAL_SCROLL_FLING);
        expected = Focal_ScrollPhysics_projectedRestOffset(&view);
        ASSERT_TRUE(view.offset == 5000.0f && view.velocity == velocities[i]);
        while (Focal_ScrollSample_advance(&view, ms += 16.0) && ++frames < 2000) {}
        ASSERT_TRUE(view.phase == FOCAL_SCROLL_REST);
        ASSERT_NEAR(view.offset, expected, 0.01f);
    }
}

UTEST(scroll_view, focus_reveal_shows_motion_next_frame)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    float low, high;
    Focal_ScrollPhysics_reset(&view, 0.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_reveal(&view, 300.0f, 360.0f, now);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_FOCUS && view.target == 60.0f);
    now += 16u;
    ASSERT_TRUE(Focal_ScrollSample_advance(&view, now));
    ASSERT_TRUE(view.offset > 0.0f);
    /* A second step during focus motion reveals relative to its target. */
    Focal_ScrollPhysics_reveal(&view, 360.0f, 420.0f, now);
    ASSERT_TRUE(view.target == 120.0f);
    ASSERT_TRUE(settle(&view, &low, &high) == 120.0f);
    ASSERT_TRUE(high <= 120.5f);
    /* Range already visible: no motion. */
    Focal_ScrollPhysics_reveal(&view, 200.0f, 260.0f, now);
    ASSERT_TRUE(!Focal_ScrollPhysics_moving(&view));
    /* Clamped to the end. */
    Focal_ScrollPhysics_scrollTo(&view, 5000.0f, now);
    ASSERT_TRUE(view.target == 700.0f);
    ASSERT_TRUE(settle(&view, &low, &high) == 700.0f);
}

UTEST(scroll_view, drag_rubber_bands_and_bounces_back)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    struct Focal_ScrollIndicator indicator;
    float low, high;
    Focal_ScrollPhysics_reset(&view, 0.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_drag(&view, 0.0f);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 20.0f, 0.0f,
                                            now);
    ASSERT_TRUE(indicator.opacity == 0.0f);
    Focal_ScrollPhysics_drag(&view, 100.0f);
    ASSERT_TRUE(view.offset < 0.0f && view.offset > -55.0f);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 20.0f, 0.0f,
                                            now);
    ASSERT_TRUE(indicator.opacity == 1.0f);
    Focal_ScrollPhysics_drag(&view, 101.0f);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 20.0f, 0.0f,
                                            now);
    ASSERT_TRUE(indicator.opacity == 1.0f);
    Focal_ScrollPhysics_drag(&view, 1000.0f);
    ASSERT_TRUE(view.offset > -300.0f);
    Focal_ScrollPhysics_release(&view, 0.0f);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_SPRING && view.target == 0.0f);
    ASSERT_TRUE(settle(&view, &low, &high) == 0.0f);
    ASSERT_TRUE(high <= 0.5f);
}

UTEST(scroll_view, fling_decelerates_and_bounces_at_the_end)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    float low, high, stop;
    Focal_ScrollPhysics_reset(&view, 0.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_drag(&view, 0.0f);
    Focal_ScrollPhysics_drag(&view, -50.0f);
    Focal_ScrollPhysics_release(&view, -600.0f);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_FLING);
    stop = settle(&view, &low, &high);
    ASSERT_TRUE(stop > 150.0f && stop < 700.0f);

    Focal_ScrollPhysics_reset(&view, 600.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_drag(&view, 0.0f);
    Focal_ScrollPhysics_release(&view, -3000.0f);
    stop = settle(&view, &low, &high);
    ASSERT_TRUE(stop == 700.0f);
    ASSERT_TRUE(high > 705.0f && high < 800.0f);
}

UTEST(scroll_view, overscrolled_release_only_returns_to_its_edge)
{
    check_result = utest_result;
    const float velocities[] = {-20000.0f, -1000.0f, 0.0f, 1000.0f, 20000.0f};
    const float pulls[] = {20.0f, 80.0f, 300.0f};
    unsigned int side, pull, speed;
    for (side = 0; side < 2; ++side) {
        float edge = side ? 700.0f : 0.0f;
        float direction = side ? -1.0f : 1.0f;
        for (pull = 0; pull < sizeof pulls / sizeof pulls[0]; ++pull) {
            for (speed = 0; speed < sizeof velocities / sizeof velocities[0]; ++speed) {
                struct Focal_ScrollPhysics view, held;
                unsigned int frame;
                Focal_ScrollPhysics_reset(&view, edge, 300.0f, 1000.0f);
                Focal_ScrollPhysics_drag(&view, 0.0f);
                Focal_ScrollPhysics_drag(&view, direction * pulls[pull]);
                ASSERT_TRUE((view.offset - edge) * direction < 0.0f);
                held = view;
                Focal_ScrollPhysics_release(&held, 0.0f);
                Focal_ScrollPhysics_release(&view, velocities[speed]);
                for (frame = 0; Focal_ScrollPhysics_moving(&view); ++frame) {
                    ASSERT_TRUE(frame < 200u);
                    now += 16u;
                    Focal_ScrollSample_advance(&view, now);
                    Focal_ScrollSample_advance(&held, now);
                    ASSERT_TRUE(view.phase != FOCAL_SCROLL_FLING);
                    /* Release speed cannot add travel to the rubber band's
                     * measured held-pull recovery, in either direction. */
                    ASSERT_TRUE(view.offset == held.offset && view.velocity == held.velocity);
                    ASSERT_TRUE((view.offset - edge) * direction <= 0.0f);
                }
                ASSERT_TRUE(view.offset == edge && view.velocity == 0.0f);
            }
        }
    }
}

UTEST(scroll_view, catching_a_fling_stops_it)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    float caught;
    Focal_ScrollPhysics_reset(&view, 0.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_drag(&view, 0.0f);
    Focal_ScrollPhysics_release(&view, -2000.0f);
    run(&view, 64u);
    caught = view.offset;
    Focal_ScrollPhysics_drag(&view, 0.0f);
    run(&view, 64u);
    ASSERT_TRUE(view.offset == caught);
    Focal_ScrollPhysics_release(&view, 0.0f);
    ASSERT_TRUE(!Focal_ScrollPhysics_moving(&view));
}

UTEST(scroll_view, short_content_only_bounces)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    float low, high;
    Focal_ScrollPhysics_reset(&view, 40.0f, 300.0f, 200.0f);
    ASSERT_TRUE(view.offset == 0.0f && view.max_offset == 0.0f);
    Focal_ScrollPhysics_drag(&view, 0.0f);
    Focal_ScrollPhysics_drag(&view, -80.0f);
    ASSERT_TRUE(view.offset > 0.0f && view.offset < 80.0f);
    Focal_ScrollPhysics_release(&view, -500.0f);
    ASSERT_TRUE(settle(&view, &low, &high) == 0.0f);
}

UTEST(scroll_view, resize_returns_an_overshoot_into_range)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    float low, high;
    Focal_ScrollPhysics_reset(&view, 700.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_resize(&view, 300.0f, 800.0f);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_SPRING && view.target == 500.0f);
    ASSERT_TRUE(settle(&view, &low, &high) == 500.0f);
}

UTEST(scroll_view, indicator_geometry)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    struct Focal_ScrollPhysics *read_only_view;
    struct Focal_ScrollIndicator indicator;

    Focal_ScrollPhysics_reset(&view, 350.0f, 300.0f, 1000.0f);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 24.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(near(indicator.length, 84.0f, 0.001f));
    ASSERT_TRUE(near(indicator.position, 108.0f, 0.001f));

    view.offset = -10.0f;
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 24.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(near(indicator.length, 74.0f, 0.001f));
    ASSERT_TRUE(indicator.position == 10.0f);

    view.offset = view.max_offset + 10.0f;
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 24.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(near(indicator.length, 74.0f, 0.001f));
    ASSERT_TRUE(near(indicator.position, 216.0f, 0.001f));

    view.offset = -100.0f;
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 24.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(near(indicator.length, 7.0f * 288.0f / 163.0f, 0.001f));
    ASSERT_TRUE(indicator.position == 10.0f);
    view.offset = view.max_offset + 100.0f;
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 24.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(near(indicator.length, 7.0f * 288.0f / 163.0f, 0.001f));
    ASSERT_TRUE(near(indicator.position,
                300.0f - 10.0f - 7.0f * 288.0f / 163.0f, 0.001f));

    Focal_ScrollPhysics_reset(&view, 4850.0f, 300.0f, 10000.0f);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 24.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(near(indicator.length, 64.0f, 0.001f));
    ASSERT_TRUE(near(indicator.position, 118.0f, 0.001f));

    Focal_ScrollPhysics_reset(&view, 0.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_scrollTo(&view, 100.0f, now);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 20.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(indicator.opacity == 1.0f);
    ASSERT_TRUE(Focal_ScrollSample_indicatorAnimating(&view, 0u));

    Focal_ScrollPhysics_reset(&view, 0.0f, 300.0f, 200.0f);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 20.0f, 10.0f,
                                            0u);
    ASSERT_TRUE(indicator.opacity == 0.0f);
    ASSERT_TRUE(!Focal_ScrollSample_indicatorAnimating(&view, 0u));

    Focal_ScrollPhysics_reset(&view, 350.0f, 300.0f, 1000.0f);
    read_only_view = &view;
    indicator = Focal_ScrollSample_indicator(read_only_view, 300.0f, 20.0f,
                                            10.0f, 10000u);
    ASSERT_TRUE(indicator.opacity == 0.0f);
    ASSERT_TRUE(!Focal_ScrollSample_indicatorAnimating(read_only_view, 10000u));
}

UTEST(scroll_view, scrubbing_and_indicator_fade)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    struct Focal_ScrollPhysics *read_only_view;
    struct Focal_ScrollIndicator indicator;

    Focal_ScrollPhysics_reset(&view, 100.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_scrubBegin(&view);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_SCRUB);
    ASSERT_TRUE(!Focal_ScrollPhysics_moving(&view));
    ASSERT_TRUE(Focal_ScrollPhysics_restOffset(&view) == 100.0f);
    indicator = Focal_ScrollSample_indicator(&view, 300.0f, 20.0f, 10.0f,
                                            700u);
    ASSERT_TRUE(indicator.opacity == 1.0f);
    Focal_ScrollPhysics_scrub(&view, 28.0f, 200.0f, 60.0f);
    ASSERT_TRUE(near(view.offset, 100.0f +
                (28.0f - 10.0f * 288.0f / 163.0f) * 5.0f, 0.001f));
    ASSERT_TRUE(view.velocity == 0.0f);
    ASSERT_TRUE(near(Focal_ScrollPhysics_restOffset(&view), 100.0f +
                (28.0f - 10.0f * 288.0f / 163.0f) * 5.0f, 0.001f));
    Focal_ScrollPhysics_scrub(&view, -100.0f, 200.0f, 60.0f);
    ASSERT_TRUE(view.offset < 0.0f && view.offset > -300.0f);
    ASSERT_TRUE(view.velocity == 0.0f);
    Focal_ScrollPhysics_scrub(&view, 50.0f, 200.0f, 60.0f);
    ASSERT_TRUE(near(view.offset, 100.0f +
                (50.0f - 10.0f * 288.0f / 163.0f) * 5.0f, 0.001f));
    Focal_ScrollPhysics_scrubEnd(&view, 0.0f, 200.0f);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_REST);
    ASSERT_TRUE(!Focal_ScrollPhysics_moving(&view));
    ASSERT_TRUE(view.velocity == 0.0f);
    ASSERT_TRUE(near(Focal_ScrollPhysics_restOffset(&view), 100.0f +
                (50.0f - 10.0f * 288.0f / 163.0f) * 5.0f, 0.001f));

    read_only_view = &view;
    ASSERT_TRUE(view.motion_time_pending && view.last_motion_ms == 0u);
    indicator = Focal_ScrollSample_indicator(read_only_view, 300.0f, 20.0f,
                                            10.0f, 900u);
    ASSERT_TRUE(indicator.opacity == 1.0f);
    ASSERT_TRUE(Focal_ScrollSample_indicatorAnimating(read_only_view, 900u));
    ASSERT_TRUE(view.motion_time_pending && view.last_motion_ms == 0u);

    ASSERT_TRUE(!Focal_ScrollSample_advance(&view, 1000u));
    ASSERT_TRUE(!view.motion_time_pending && view.last_motion_ms == 1000u);
    indicator = Focal_ScrollSample_indicator(read_only_view, 300.0f, 20.0f,
                                            10.0f, 2000u);
    ASSERT_TRUE(indicator.opacity == 1.0f);
    ASSERT_TRUE(Focal_ScrollSample_indicatorAnimating(read_only_view, 2000u));
    indicator = Focal_ScrollSample_indicator(read_only_view, 300.0f, 20.0f,
                                            10.0f, 2001u);
    ASSERT_TRUE(indicator.opacity > 0.999f && indicator.opacity < 1.0f);
    indicator = Focal_ScrollSample_indicator(read_only_view, 300.0f, 20.0f,
                                            10.0f, 2125u);
    ASSERT_TRUE(near(indicator.opacity, 0.5f, 0.001f));
    indicator = Focal_ScrollSample_indicator(read_only_view, 300.0f, 20.0f,
                                            10.0f, 2250u);
    ASSERT_TRUE(indicator.opacity == 0.0f);
    ASSERT_TRUE(!Focal_ScrollSample_indicatorAnimating(read_only_view, 2250u));
}

UTEST(scroll_view, scrub_release_uses_fling_and_boundary_bounce)
{
    check_result = utest_result;
    struct Focal_ScrollPhysics view;
    float low, high;

    Focal_ScrollPhysics_reset(&view, 300.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_scrubBegin(&view);
    Focal_ScrollPhysics_scrub(&view, 0.0f, 200.0f, 60.0f);
    Focal_ScrollPhysics_scrubEnd(&view, 100.0f, 200.0f);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_FLING);
    ASSERT_TRUE(near(view.velocity, 0.654063f * 100.0f * 5.0f, 0.001f));

    Focal_ScrollPhysics_reset(&view, 700.0f, 300.0f, 1000.0f);
    Focal_ScrollPhysics_scrubBegin(&view);
    Focal_ScrollPhysics_scrub(&view, 0.0f, 200.0f, 60.0f);
    Focal_ScrollPhysics_scrubEnd(&view, 500.0f, 200.0f);
    ASSERT_TRUE(view.phase == FOCAL_SCROLL_FLING);
    ASSERT_TRUE(settle(&view, &low, &high) == 700.0f);
    ASSERT_TRUE(high > 700.0f);
}

/* Equal in-bounds content state/velocity gives equal boundary entry for finger
 * and thumb. An already stretched finger release uses held-pull recovery;
 * thumb releases retain UIKit's measured outward momentum. */
UTEST(scroll_view, boundary_entry_is_symmetric_and_input_independent)
{
    check_result = utest_result;
    const float scale = 288.0f / 163.0f;
    const float viewport = 667.0f * scale, content = 13340.0f * scale;
    const float track = 661.0f * scale, maximum = content - viewport;
    const float speeds[] = {1250.0f, 2500.0f, 6000.0f, 30000.0f};
    unsigned int distance, speed, side, frame;
    for (distance = 0; distance < 2; ++distance) {
        for (speed = 0; speed < sizeof speeds / sizeof speeds[0]; ++speed) {
            struct Focal_ScrollPhysics finger[2], thumb[2];
            float raw = distance ? 150.0f * scale : 0.0f;
            float velocity = speeds[speed] * scale;
            for (side = 0; side < 2; ++side) {
                float sign = side ? 1.0f : -1.0f;
                float boundary = side ? maximum : 0.0f;
                Focal_ScrollPhysics_reset(&finger[side], boundary, viewport, content);
                Focal_ScrollPhysics_drag(&finger[side], 0.0f);
                Focal_ScrollPhysics_drag(&finger[side], -sign * (10.0f * scale + raw));
                Focal_ScrollPhysics_reset(&thumb[side], boundary, viewport, content);
                Focal_ScrollPhysics_scrubBegin(&thumb[side]);
                Focal_ScrollPhysics_scrub(&thumb[side],
                    sign * (10.0f * scale + raw * track / content), track, 36.0f * scale);
                ASSERT_TRUE(near(finger[side].offset, thumb[side].offset, 0.01f));
                Focal_ScrollPhysics_release(&finger[side], -sign * velocity);
                Focal_ScrollPhysics_scrubEnd(&thumb[side],
                    sign * velocity * track / (0.654063f * content), track);
            }
            for (frame = 0; frame < 100; ++frame) {
                float ms = (float)frame * (1000.0f / 60.0f);
                for (side = 0; side < 2; ++side) {
                    Focal_ScrollSample_advance(&finger[side], ms);
                    Focal_ScrollSample_advance(&thumb[side], ms);
                    if (!distance) {
                        ASSERT_TRUE(near(finger[side].offset, thumb[side].offset, 0.03f));
                        ASSERT_TRUE(near(finger[side].velocity, thumb[side].velocity, 0.05f));
                        ASSERT_TRUE(finger[side].phase == thumb[side].phase);
                    } else {
                        ASSERT_TRUE(finger[side].phase != FOCAL_SCROLL_FLING);
                        ASSERT_TRUE(side ? finger[side].offset >= maximum : finger[side].offset <= 0.0f);
                    }
                }
                if (thumb[0].phase == FOCAL_SCROLL_REST ||
                    thumb[1].phase == FOCAL_SCROLL_REST) {
                    /* Float rounding can put opposite ends on either side of
                     * the subpixel terminal snap for one display frame. */
                    ASSERT_TRUE(near(-thumb[0].offset,
                                thumb[1].offset - maximum, scale));
                    ASSERT_TRUE(near(-thumb[0].velocity, thumb[1].velocity, 50.0f));
                } else {
                    ASSERT_TRUE(near(-thumb[0].offset,
                                thumb[1].offset - maximum, 0.03f));
                    ASSERT_TRUE(near(-thumb[0].velocity, thumb[1].velocity, 0.2f));
                }
            }
        }
    }
}

/* A row far outside the viewport scrolls in from a viewport away, the same in
 * both directions, and a new target turns the motion from where it is. */
UTEST(scroll_view, large_key_reveal_scrolls_the_last_viewport)
{
    check_result = utest_result;
    const float viewport = 1000.0f, content = 20000.0f, maximum = content - viewport;
    struct Focal_ScrollPhysics top, bottom;
    Focal_ScrollPhysics_reset(&top, 9000.0f, viewport, content);
    Focal_ScrollPhysics_reset(&bottom, maximum - 9000.0f, viewport, content);
    Focal_ScrollPhysics_revealWithInertia(&top, 2100.0f, 2160.0f, 100.0f, 0.0f);
    Focal_ScrollPhysics_revealWithInertia(&bottom, content - 2160.0f, content - 2100.0f, 100.0f, 0.0f);
    ASSERT_TRUE(near(top.target, 2000.0f, 0.01f));
    ASSERT_TRUE(near(top.offset, 3000.0f, 0.01f));
    ASSERT_TRUE(near(top.target + bottom.target, maximum, 0.01f));
    ASSERT_TRUE(near(top.offset + bottom.offset, maximum, 0.01f));
    Focal_ScrollSample_advance(&top, 25.0f);
    Focal_ScrollSample_advance(&bottom, 25.0f);
    ASSERT_TRUE(top.offset < 3000.0f && top.offset > 2000.0f);
    ASSERT_TRUE(near(top.offset + bottom.offset, maximum, 0.05f));

    /* The view sampled last: the sampler follows one motion at a time. */
    const float before = bottom.offset;
    Focal_ScrollPhysics_scrollTo(&bottom, maximum - 3500.0f, 25.0f);
    ASSERT_TRUE(bottom.offset == before);
    Focal_ScrollSample_advance(&bottom, 42.0f);
    ASSERT_TRUE(bottom.offset < before && bottom.offset > maximum - 3500.0f);
}

UTEST_MAIN()
