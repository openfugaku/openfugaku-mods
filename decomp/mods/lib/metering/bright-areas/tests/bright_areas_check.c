#include "utest.h"
#include "fm_bright_areas.h"

static short scene[FM_BRIGHT_AREAS_CELLS];

/* `count` cells spread over the frame at `bright`, the others at `rest`. */
static const short *with(int count, int bright, int rest)
{
    for (int i = 0; i < FM_BRIGHT_AREAS_CELLS; ++i) scene[i] = (short)rest;
    for (int i = 0; i < count; ++i) scene[(i * 37) % FM_BRIGHT_AREAS_CELLS] = (short)bright;
    return scene;
}

enum { LEAST = FM_BRIGHT_AREAS_LEAST, MOST = FM_BRIGHT_AREAS_MOST, HIGHLIGHTS = FM_BRIGHT_AREAS_HIGHLIGHTS };

UTEST(bright_areas, a_flat_scene_is_a_little_darker_than_metered)
{
    ASSERT_EQ(500 + LEAST, FM_BrightAreas_expose(with(0, 0, 500)));
    ASSERT_EQ(-300 + LEAST, FM_BrightAreas_expose(with(0, 0, -300)));
}

UTEST(bright_areas, a_backlit_person_does_not_brighten_the_background)
{
    /* the same background at 800, with nobody and with dark people in up to 60 % of the frame */
    ASSERT_EQ(800 + LEAST, FM_BrightAreas_expose(with(256, 800, 0)));
    ASSERT_EQ(800 + LEAST, FM_BrightAreas_expose(with(200, 800, 300)));
    ASSERT_EQ(800 + LEAST, FM_BrightAreas_expose(with(102, 800, 300)));
}

UTEST(bright_areas, the_harshest_highlights_decide_how_dark_it_gets)
{
    /* 20 bright cells: whatever their brightness, they end up at the same place in the picture */
    for (int bright = 500; bright <= 700; bright += 50)
        ASSERT_EQ(bright - HIGHLIGHTS, FM_BrightAreas_expose(with(20, bright, 200)));
}

UTEST(bright_areas, the_background_never_goes_fully_black)
{
    ASSERT_EQ((18 * 1500 + 82 * 100) / 100 + MOST, FM_BrightAreas_expose(with(20, 1500, 100)));
}

UTEST(bright_areas, the_suns_disc_or_a_bare_lamp_does_not_count)
{
    ASSERT_EQ(100 + LEAST, FM_BrightAreas_expose(with(2, 1500, 100)));
}

UTEST(bright_areas, the_order_of_the_cells_does_not_matter)
{
    for (int i = 0; i < FM_BRIGHT_AREAS_CELLS; ++i) scene[i] = (short)(i * 4);
    int rising = FM_BrightAreas_expose(scene);
    for (int i = 0; i < FM_BRIGHT_AREAS_CELLS; ++i) scene[i] = (short)((255 - i) * 4);
    ASSERT_EQ(rising, FM_BrightAreas_expose(scene));
    /* cells 248 to 253 are the highlights, 154 to 253 the background */
    ASSERT_EQ(1002 - HIGHLIGHTS, rising);
}

UTEST_MAIN()
