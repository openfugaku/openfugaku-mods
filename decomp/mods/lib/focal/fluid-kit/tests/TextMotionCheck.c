#include "../core/TextMotion.h"
#include "motion_host.h"

/* The progress spring is an animation of the label's owned layer, so the
 * checks that move it run in a toolkit (motion_host.h). */

static struct Focal_FluidTextRun layout(const char *text)
{
    struct Focal_FluidTextRun run;
    if (!Focal_FluidTextRun_read(&run, text, 1)) abort();
    for (unsigned int i = 0; i < run.count; ++i) {
        run.glyphs[i].x = run.width;
        run.width += 10;
    }
    return run;
}

/* Present the frame for `now_ms` and read the text as that frame shows
 * it. */
static int text_frame(struct Focal_FluidTextMotion *motion, double now_ms)
{
    host_frame(now_ms);
    return Focal_FluidTextMotion_follow(motion, now_ms);
}

MOTION_UTEST(text_motion, shared_letters_and_reversal)
{
    struct Focal_FluidTextMotion motion = {0};
    Focal_FluidTextMotion_attach(&motion, host_layer());
    const struct Focal_FluidTextRun first = layout("Get"), second = layout("Open");
    Focal_FluidTextMotion_set(&motion, &first, 16, 0, 0);
    Focal_FluidTextMotion_set(&motion, &second, 16, 0, 1);
    EXPECT_EQ(10.0f, Focal_FluidTextMotion_pose(&motion, 2).x);
    EXPECT_EQ(1.0f, Focal_FluidTextMotion_pose(&motion, 2).alpha);
    EXPECT_EQ(30.0f, Focal_FluidTextMotion_width(&motion));
    ASSERT_TRUE(text_frame(&motion, 33));
    const float x = Focal_FluidTextMotion_pose(&motion, 2).x;
    const float width = Focal_FluidTextMotion_width(&motion);
    EXPECT_TRUE(x > 10 && x < 20);
    EXPECT_TRUE(width > 30 && width < 40);

    Focal_FluidTextMotion_set(&motion, &first, 16, 0, 33);
    EXPECT_EQ(x, Focal_FluidTextMotion_pose(&motion, 1).x);
    EXPECT_EQ(width, Focal_FluidTextMotion_width(&motion));
    for (int now = 49; now < 1100; now += 16) text_frame(&motion, now);
    EXPECT_EQ(0, motion.moving);
    EXPECT_EQ(3u, motion.count);
    EXPECT_EQ(30.0f, Focal_FluidTextMotion_width(&motion));
}

MOTION_UTEST(text_motion, carries_and_currency_roll_in_both_directions)
{
    struct Focal_FluidTextMotion motion = {0};
    Focal_FluidTextMotion_attach(&motion, host_layer());
    const struct Focal_FluidTextRun first = layout("$9.50"), second = layout("$10.50");
    Focal_FluidTextMotion_set(&motion, &first, 16, 0, 0);
    Focal_FluidTextMotion_set(&motion, &second, 16, 0, 1);
    EXPECT_EQ(16.0f, Focal_FluidTextMotion_pose(&motion, 2).y);
    EXPECT_EQ(0.0f, Focal_FluidTextMotion_pose(&motion, 4).y);
    EXPECT_EQ(30.0f, Focal_FluidTextMotion_pose(&motion, 4).x);
    ASSERT_EQ(7u, motion.count);
    EXPECT_EQ('9', motion.tracks[6].glyph.bytes[0]);
    EXPECT_EQ(-16.0f, motion.tracks[6].end_y);

    Focal_FluidTextMotion_set(&motion, &second, 16, 1, 1);
    Focal_FluidTextMotion_set(&motion, &first, 16, 0, 2);
    EXPECT_EQ(-16.0f, Focal_FluidTextMotion_pose(&motion, 1).y);
    EXPECT_EQ(16.0f, motion.tracks[5].end_y);
}

UTEST(text_motion, utf8_and_plain_fallback)
{
    struct Focal_FluidTextRun run;
    ASSERT_TRUE(Focal_FluidTextRun_read(&run, "é…", 0));
    ASSERT_EQ(2u, run.count);
    EXPECT_EQ(2, run.glyphs[0].length);
    EXPECT_EQ(3, run.glyphs[1].length);
    EXPECT_FALSE(Focal_FluidTextRun_read(&run, "Two\nlines", 0));
    EXPECT_FALSE(Focal_FluidTextRun_read(&run, "123456789012345678901234567890123", 0));
    EXPECT_TRUE(Focal_FluidTextRun_read(&run, "12345678901234567890123456789012", 0));
    EXPECT_FALSE(Focal_FluidTextRun_read(&run, "\xf0\x9f", 0));
}

UTEST_MAIN();
