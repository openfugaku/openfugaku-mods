/* The ladder's boxes for a 60x220 box, thirds of a stop to three stops each
 * way, without and with the arrow the viewfinder exposure ladder draws past
 * an end, and the edge cases of the layout. */
#include <stdio.h>
#include "fm_ladder_gauge.h"

static int failures;

static void expect_box(const char *name, int number, struct FM_LadderGaugeBox box, int left, int top,
                       int width, int height)
{
    if (box.left != left || box.top != top || box.width != width || box.height != height) {
        printf("%s %d: (%d,%d) %ux%u, expected (%d,%d) %dx%d\n", name, number, box.left, box.top,
               box.width, box.height, left, top, width, height);
        ++failures;
    }
}

static void expect(const char *name, int value, int expected)
{
    if (value != expected) {
        printf("%s: %d, expected %d\n", name, value, expected);
        ++failures;
    }
}

int main(void)
{
    const struct FM_LadderGauge gauge = {
        .width = 60, .height = 220, .reach = 9, .tick_every = 3,
        .tick_width = 16, .tick_height = 2, .zero_width = 30,
        .marker_width = 26, .marker_height = 8,
    };
    expect("valid", FM_LadderGauge_valid(&gauge), 1);
    expect("ticks each side", FM_LadderGauge_tickCount(&gauge), 3);

    /* Travel is (220 - 8) / 2 = 106 rows for 9 steps; the middle row is 110. */
    static const int tick_middle[] = {216, 181, 145, 110, 75, 39, 4};
    for (int tick = -3; tick <= 3; ++tick)
        expect_box("tick", tick, FM_LadderGauge_tick(&gauge, tick), tick ? 22 : 15, tick_middle[tick + 3] - 1,
                   tick ? 16 : 30, 2);

    /* One row step per third of a stop is distinct, larger values higher,
     * and the marker's middle is its tick's middle on every whole stop. */
    int previous = 221;
    for (int value = -9; value <= 9; ++value) {
        struct FM_LadderGaugeBox marker = FM_LadderGauge_marker(&gauge, value);
        if (marker.top >= previous || marker.top < 0 || marker.top + marker.height > 220) {
            printf("marker %d: top %d after %d\n", value, marker.top, previous);
            ++failures;
        }
        previous = marker.top;
        if (value % 3 == 0)
            expect("marker on its tick", marker.top + 4, tick_middle[value / 3 + 3]);
    }
    expect_box("marker", 0, FM_LadderGauge_marker(&gauge, 0), 17, 106, 26, 8);
    expect_box("marker", 1, FM_LadderGauge_marker(&gauge, 1), 17, 94, 26, 8);
    expect_box("marker", -1, FM_LadderGauge_marker(&gauge, -1), 17, 118, 26, 8);
    expect_box("marker", 9, FM_LadderGauge_marker(&gauge, 9), 17, 0, 26, 8);
    expect_box("marker", -9, FM_LadderGauge_marker(&gauge, -9), 17, 212, 26, 8);
    /* Beyond the scale the marker stays at its end. */
    expect_box("marker", 40, FM_LadderGauge_marker(&gauge, 40), 17, 0, 26, 8);
    expect_box("marker", -40, FM_LadderGauge_marker(&gauge, -40), 17, 212, 26, 8);

    /* A tick spacing that does not divide the reach leaves the ends bare. */
    struct FM_LadderGauge uneven = gauge;
    uneven.tick_every = 4;
    expect("uneven ticks each side", FM_LadderGauge_tickCount(&uneven), 2);

    struct FM_LadderGauge bad = gauge;
    bad.reach = 0;
    expect("no reach", FM_LadderGauge_valid(&bad), 0);
    bad = gauge;
    bad.tick_every = 0;
    expect("no tick spacing", FM_LadderGauge_valid(&bad), 0);
    bad = gauge;
    bad.tick_every = 10;
    expect("tick spacing past the reach", FM_LadderGauge_valid(&bad), 0);
    bad = gauge;
    bad.marker_width = 61;
    expect("marker wider than the box", FM_LadderGauge_valid(&bad), 0);
    bad = gauge;
    bad.marker_height = 221;
    expect("marker taller than the box", FM_LadderGauge_valid(&bad), 0);
    bad = gauge;
    bad.tick_height = 0;
    expect("empty tick", FM_LadderGauge_valid(&bad), 0);

    expect("beyond above", FM_LadderGauge_beyond(&gauge, 10), 1);
    expect("beyond below", FM_LadderGauge_beyond(&gauge, -10), -1);
    expect("at the top end", FM_LadderGauge_beyond(&gauge, 9), 0);
    expect("at the bottom end", FM_LadderGauge_beyond(&gauge, -9), 0);

    /* The exposure ladder's gauge: 14 rows free past each end for an arrow
     * of three bars of 3 rows, 2 rows from the marker. Travel is
     * 106 - 14 = 92 rows. */
    const struct FM_LadderGauge arrowed = {
        .width = 60, .height = 220, .reach = 9, .tick_every = 3,
        .tick_width = 16, .tick_height = 2, .zero_width = 30,
        .marker_width = 26, .marker_height = 8,
        .end_space = 14, .arrow_width = 20, .arrow_bar_height = 3, .arrow_gap = 2, .arrow_bars = 3,
    };
    expect("arrowed valid", FM_LadderGauge_valid(&arrowed), 1);
    static const int arrowed_middle[] = {202, 171, 141, 110, 79, 49, 18};
    for (int tick = -3; tick <= 3; ++tick)
        expect_box("arrowed tick", tick, FM_LadderGauge_tick(&arrowed, tick), tick ? 22 : 15,
                   arrowed_middle[tick + 3] - 1, tick ? 16 : 30, 2);
    expect_box("arrowed marker", 9, FM_LadderGauge_marker(&arrowed, 9), 17, 14, 26, 8);
    expect_box("arrowed marker", 15, FM_LadderGauge_marker(&arrowed, 15), 17, 14, 26, 8);
    expect_box("arrowed marker", -15, FM_LadderGauge_marker(&arrowed, -15), 17, 198, 26, 8);
    /* Above: the widest bar just over the marker, the tip at the top. */
    expect_box("up arrow", 0, FM_LadderGauge_arrow(&arrowed, 1, 0), 20, 9, 20, 3);
    expect_box("up arrow", 1, FM_LadderGauge_arrow(&arrowed, 1, 1), 23, 6, 13, 3);
    expect_box("up arrow", 2, FM_LadderGauge_arrow(&arrowed, 1, 2), 27, 3, 6, 3);
    /* Below: mirrored. */
    expect_box("down arrow", 0, FM_LadderGauge_arrow(&arrowed, -1, 0), 20, 208, 20, 3);
    expect_box("down arrow", 1, FM_LadderGauge_arrow(&arrowed, -1, 1), 23, 211, 13, 3);
    expect_box("down arrow", 2, FM_LadderGauge_arrow(&arrowed, -1, 2), 27, 214, 6, 3);

    bad = arrowed;
    bad.end_space = 10;
    expect("arrow past the box's edge", FM_LadderGauge_valid(&bad), 0);
    bad = arrowed;
    bad.arrow_width = 61;
    expect("arrow wider than the box", FM_LadderGauge_valid(&bad), 0);
    bad = arrowed;
    bad.arrow_bar_height = 0;
    expect("empty arrow bar", FM_LadderGauge_valid(&bad), 0);
    bad = arrowed;
    bad.arrow_width = 2;
    expect("arrow narrower than its bars", FM_LadderGauge_valid(&bad), 0);
    bad = gauge;
    bad.end_space = 106;
    expect("no travel left", FM_LadderGauge_valid(&bad), 0);

    return failures ? 1 : 0;
}
