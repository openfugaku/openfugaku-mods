/* The strips against a display that counts: which strips a damage paints,
 * that every picture made is the strip's one picture or was freed, and what
 * a refusal or a failed paint leaves behind. */
#include "focal_picture_strips.h"
#include "utest.h"

#include <string.h>

enum { WIDTH = 720, HEIGHT = 480, ROWS = 96, STRIPS = 5 };

/* The display: every picture is a slot holding the rows and the stamp it
 * was made with. */
struct display {
    struct { int live, first_row, rows; uint32_t stamp; } slots[256];
    int made, freed, live, most_live, budget;
    int paints, fail_paint_at;
    int asked, not_ready, changes_since_asked, unasked_changes;
    int order[64], order_count;
    uint32_t stamp;
};

static uint32_t buffer[WIDTH * ROWS];

static int paint(void *context, uint32_t *pixels, int first_row, int rows)
{
    struct display *display = context;
    ++display->paints;
    if (first_row == display->fail_paint_at)
        return -1;
    pixels[0] = display->stamp + (uint32_t)first_row;
    pixels[WIDTH * rows - 1] = ~pixels[0];
    return 0;
}

static void drop(void *context, void *picture)
{
    struct display *display = context;
    const int slot = (int)((char *)picture - (char *)display->slots) / (int)sizeof display->slots[0];
    display->unasked_changes += !display->asked;
    display->slots[slot].live = 0;
    ++display->freed;
    --display->live;
}

/* Replace: free the old picture, then make the new one. */
static void *put(void *context, void *picture, const uint32_t *pixels, int first_row, int rows)
{
    struct display *display = context;
    int slot;
    display->unasked_changes += !display->asked;
    if (picture)
        drop(context, picture);
    if (display->order_count < 64)
        display->order[display->order_count++] = first_row;
    if (display->live >= display->budget)
        return 0;
    if (pixels[WIDTH * rows - 1] != ~pixels[0])
        return 0;
    for (slot = 0; display->slots[slot].live; ++slot) {}
    display->slots[slot].live = 1;
    display->slots[slot].first_row = first_row;
    display->slots[slot].rows = rows;
    display->slots[slot].stamp = pixels[0];
    ++display->made;
    if (++display->live > display->most_live)
        display->most_live = display->live;
    return &display->slots[slot];
}

static int ready(void *context)
{
    struct display *display = context;
    ++display->asked;
    return !display->not_ready;
}

static struct Focal_PictureStripsHost host(struct display *display)
{
    memset(display, 0, sizeof *display);
    display->budget = 1000;
    display->fail_paint_at = -1;
    return (struct Focal_PictureStripsHost){display, paint, put, drop, ready};
}

/* Rows the display shows, as a bit per strip-sized band, with no row shown
 * twice. */
static uint32_t shown(const struct display *display, int *overlap)
{
    uint32_t bands = 0;
    *overlap = 0;
    for (int slot = 0; slot < 256; ++slot)
        if (display->slots[slot].live) {
            const uint32_t bit = 1u << (display->slots[slot].first_row / ROWS);
            *overlap += (bands & bit) != 0;
            bands |= bit;
        }
    return bands;
}

static void damage(struct Focal_PictureStrips *strips, int x0, int y0, int x1, int y1)
{
    const struct FM_Rect rectangle = {x0, y0, x1, y1};
    Focal_PictureStrips_damage(strips, rectangle);
}

UTEST(strips, a_height_that_fits_the_buffer_and_the_strip_limit)
{
    EXPECT_EQ(96, Focal_PictureStrips_rows(720, 480, 96, 720 * 96));
    /* A smaller buffer lowers it; a narrower screen does not raise it. */
    EXPECT_EQ(48, Focal_PictureStrips_rows(720, 480, 96, 720 * 48 + 719));
    EXPECT_EQ(96, Focal_PictureStrips_rows(640, 480, 96, 720 * 96));
    EXPECT_EQ(480, Focal_PictureStrips_rows(720, 480, 1000, 720 * 480));
    /* 480 rows in at most 32 strips need 15 rows a strip. */
    EXPECT_EQ(15, Focal_PictureStrips_rows(720, 480, 15, 720 * 15));
    EXPECT_EQ(0, Focal_PictureStrips_rows(720, 480, 14, 720 * 96));
    EXPECT_EQ(0, Focal_PictureStrips_rows(720, 480, 96, 720 * 14));
    EXPECT_EQ(0, Focal_PictureStrips_rows(720, 480, 0, 720 * 96));
    EXPECT_EQ(0, Focal_PictureStrips_rows(0, 480, 96, 720 * 96));
}

UTEST(strips, sizes_that_cannot_be_kept_are_refused)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost good = host(&display), bad;
    EXPECT_EQ(0, Focal_PictureStrips_init(&strips, &good, buffer, WIDTH, HEIGHT, ROWS));
    EXPECT_EQ(STRIPS, (int)strips.count);
    EXPECT_EQ(-1, Focal_PictureStrips_init(&strips, &good, buffer, WIDTH, HEIGHT, 0));
    EXPECT_EQ(-1, Focal_PictureStrips_init(&strips, &good, buffer, 0, HEIGHT, ROWS));
    EXPECT_EQ(-1, Focal_PictureStrips_init(&strips, &good, 0, WIDTH, HEIGHT, ROWS));
    /* 33 strips. */
    EXPECT_EQ(-1, Focal_PictureStrips_init(&strips, &good, buffer, WIDTH, 33, 1));
    EXPECT_EQ(0, Focal_PictureStrips_init(&strips, &good, buffer, WIDTH, 32, 1));
    bad = good;
    bad.put = 0;
    EXPECT_EQ(-1, Focal_PictureStrips_init(&strips, &bad, buffer, WIDTH, HEIGHT, ROWS));
    bad = good;
    bad.ready = 0;
    EXPECT_EQ(0, Focal_PictureStrips_init(&strips, &bad, buffer, WIDTH, HEIGHT, ROWS));
}

UTEST(strips, rows_map_to_the_strips_they_touch)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost h = host(&display);
    ASSERT_EQ(0, Focal_PictureStrips_init(&strips, &h, buffer, WIDTH, HEIGHT, ROWS));
    EXPECT_EQ(0x01u, Focal_PictureStrips_touched(&strips, 0, 1));
    EXPECT_EQ(0x01u, Focal_PictureStrips_touched(&strips, 0, 96));
    EXPECT_EQ(0x03u, Focal_PictureStrips_touched(&strips, 0, 97));
    EXPECT_EQ(0x02u, Focal_PictureStrips_touched(&strips, 96, 192));
    EXPECT_EQ(0x06u, Focal_PictureStrips_touched(&strips, 191, 193));
    EXPECT_EQ(0x10u, Focal_PictureStrips_touched(&strips, 479, 480));
    EXPECT_EQ(0x1fu, Focal_PictureStrips_touched(&strips, -50, 5000));
    EXPECT_EQ(0x10u, Focal_PictureStrips_touched(&strips, 400, 5000));
    EXPECT_EQ(0u, Focal_PictureStrips_touched(&strips, 480, 600));
    EXPECT_EQ(0u, Focal_PictureStrips_touched(&strips, -20, 0));
    EXPECT_EQ(0u, Focal_PictureStrips_touched(&strips, 100, 100));
    EXPECT_EQ(0u, Focal_PictureStrips_touched(&strips, 200, 100));
    for (int index = 0; index < STRIPS; ++index) {
        EXPECT_EQ(index * ROWS, Focal_PictureStrips_top(&strips, index));
        EXPECT_EQ(ROWS, Focal_PictureStrips_height(&strips, index));
    }

    /* Rectangles: only rows count, but a rectangle with no columns on the
     * screen changes nothing. */
    damage(&strips, 10, 100, 20, 110);
    EXPECT_EQ(0x02u, strips.damaged);
    damage(&strips, 10, 300, 10, 400);
    damage(&strips, 30, 300, 20, 400);
    damage(&strips, 720, 300, 800, 400);
    damage(&strips, -30, 300, 0, 400);
    damage(&strips, 5, 300, 6, 300);
    EXPECT_EQ(0x02u, strips.damaged);
    damage(&strips, -30, 300, 1, 310);
    EXPECT_EQ(0x0au, strips.damaged);
    Focal_PictureStrips_damageAll(&strips);
    EXPECT_EQ(0x1fu, strips.damaged);
}

UTEST(strips, a_height_the_strips_do_not_divide_ends_in_a_short_strip)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost h = host(&display);
    ASSERT_EQ(0, Focal_PictureStrips_init(&strips, &h, buffer, WIDTH, 250, ROWS));
    EXPECT_EQ(3, (int)strips.count);
    EXPECT_EQ(58, Focal_PictureStrips_height(&strips, 2));
    EXPECT_EQ(0x04u, Focal_PictureStrips_touched(&strips, 249, 250));
    EXPECT_EQ(0u, Focal_PictureStrips_touched(&strips, 250, 288));
    Focal_PictureStrips_show(&strips);
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(3, display.made);
    EXPECT_EQ(58, display.slots[2].rows);
    EXPECT_EQ(192, display.slots[2].first_row);
}

UTEST(strips, only_damaged_strips_are_painted_and_each_keeps_one_picture)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost h = host(&display);
    int overlap;
    ASSERT_EQ(0, Focal_PictureStrips_init(&strips, &h, buffer, WIDTH, HEIGHT, ROWS));

    /* Hidden: damage waits and the display is untouched. */
    damage(&strips, 0, 0, WIDTH, HEIGHT);
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(0, display.paints + display.made + display.asked);

    Focal_PictureStrips_show(&strips);
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(5, display.made);
    EXPECT_EQ(0, display.freed);
    EXPECT_EQ(0x1fu, strips.stats.last_strips);
    EXPECT_EQ(0x1fu, shown(&display, &overlap));
    EXPECT_EQ(0, overlap);
    /* Top to bottom. */
    for (int index = 0; index < STRIPS; ++index)
        EXPECT_EQ(index * ROWS, display.order[index]);

    /* Nothing changed: nothing is painted and the display is not asked. */
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(5, display.paints);
    EXPECT_EQ(1, display.asked);

    /* A row from 192 to 276 and one from 288 to 372: two strips. */
    display.stamp = 0x1000;
    damage(&strips, 12, 192, 708, 276);
    damage(&strips, 12, 288, 708, 372);
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(7, display.paints);
    EXPECT_EQ(7, display.made);
    EXPECT_EQ(2, display.freed);
    EXPECT_EQ(0x0cu, strips.stats.last_strips);
    EXPECT_EQ(0x1fu, shown(&display, &overlap));
    EXPECT_EQ(0, overlap);
    /* The two new pictures hold the new frame, the others the old one. */
    for (int slot = 0, fresh = 0; slot < 256; ++slot)
        if (display.slots[slot].live) {
            const int index = display.slots[slot].first_row / ROWS;
            fresh = index == 2 || index == 3;
            EXPECT_EQ((fresh ? 0x1000u : 0u) + (uint32_t)display.slots[slot].first_row,
                      display.slots[slot].stamp);
        }

    /* Many frames: the display never holds more than a screen of pictures. */
    for (int frame = 0; frame < 1000; ++frame) {
        damage(&strips, 0, frame % HEIGHT, WIDTH, frame % HEIGHT + 100);
        EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    }
    EXPECT_EQ(5, display.live);
    EXPECT_EQ(5, display.most_live);
    EXPECT_EQ(5, Focal_PictureStrips_pictures(&strips));
    EXPECT_EQ(display.made - display.freed, display.live);
    EXPECT_EQ(0, display.unasked_changes);
    EXPECT_EQ((uint32_t)display.asked, strips.stats.presents);
    EXPECT_EQ((uint32_t)display.made, strips.stats.painted);
}

UTEST(strips, hide_frees_every_picture_and_show_paints_the_screen_again)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost h = host(&display);
    int overlap;
    ASSERT_EQ(0, Focal_PictureStrips_init(&strips, &h, buffer, WIDTH, HEIGHT, ROWS));
    /* Hiding what was never shown asks nothing of the display. */
    Focal_PictureStrips_hide(&strips);
    EXPECT_EQ(0, display.asked + display.freed);
    for (int cycle = 0; cycle < 100; ++cycle) {
        Focal_PictureStrips_show(&strips);
        Focal_PictureStrips_show(&strips);
        EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
        EXPECT_EQ(0x1fu, shown(&display, &overlap));
        EXPECT_EQ(5, display.live);
        /* Damage while shown, then hidden before it is painted. */
        damage(&strips, 0, 100, 10, 110);
        Focal_PictureStrips_hide(&strips);
        Focal_PictureStrips_hide(&strips);
        EXPECT_EQ(0, display.live);
        EXPECT_EQ(0, Focal_PictureStrips_pictures(&strips));
        EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
        EXPECT_EQ(0, display.live);
    }
    EXPECT_EQ(500, display.made);
    EXPECT_EQ(500, display.freed);
    EXPECT_EQ(500u, strips.stats.dropped);
    EXPECT_EQ(0, display.unasked_changes);
}

UTEST(strips, a_refused_strip_leaks_nothing_and_is_tried_again)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost h = host(&display);
    int overlap;
    ASSERT_EQ(0, Focal_PictureStrips_init(&strips, &h, buffer, WIDTH, HEIGHT, ROWS));
    Focal_PictureStrips_show(&strips);

    /* Room for three pictures: the lower two strips are refused. */
    display.budget = 3;
    EXPECT_EQ(2, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(3, display.live);
    EXPECT_EQ(2u, strips.stats.refused);
    EXPECT_EQ(0x07u, shown(&display, &overlap));
    EXPECT_EQ(0x18u, strips.damaged);
    EXPECT_EQ(3, Focal_PictureStrips_pictures(&strips));

    /* Still no room: only the missing strips are tried, and nothing leaks. */
    EXPECT_EQ(2, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(7, display.paints);
    EXPECT_EQ(3, display.live);
    EXPECT_EQ(3, display.made);

    /* A shown strip that changes while the display is full is replaced in
     * its own room. */
    damage(&strips, 0, 0, WIDTH, 10);
    EXPECT_EQ(2, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(4, display.made);
    EXPECT_EQ(1, display.freed);
    EXPECT_EQ(3, display.live);

    /* Room returns: the screen becomes whole. */
    display.budget = 5;
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(0x1fu, shown(&display, &overlap));
    EXPECT_EQ(0, overlap);
    EXPECT_EQ(5, display.live);
    EXPECT_EQ(0u, strips.damaged);

    /* The display refuses a strip it showed: its old picture is gone, the
     * strip shows nothing and is not counted as a picture. */
    display.budget = 0;
    damage(&strips, 0, 200, WIDTH, 210);
    EXPECT_EQ(1, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(4, display.live);
    EXPECT_EQ(4, Focal_PictureStrips_pictures(&strips));
    EXPECT_EQ(0x1bu, shown(&display, &overlap));
    EXPECT_EQ(display.made - display.freed, display.live);

    Focal_PictureStrips_hide(&strips);
    EXPECT_EQ(0, display.live);
    EXPECT_EQ(display.made, display.freed);
    EXPECT_EQ(0, display.unasked_changes);
}

UTEST(strips, a_display_that_is_not_ready_is_left_alone_until_it_is)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost h = host(&display);
    int overlap;
    ASSERT_EQ(0, Focal_PictureStrips_init(&strips, &h, buffer, WIDTH, HEIGHT, ROWS));
    Focal_PictureStrips_show(&strips);
    display.not_ready = 1;
    EXPECT_EQ(5, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(0, display.paints + display.made);
    EXPECT_EQ(1u, strips.stats.deferred);
    EXPECT_EQ(0u, strips.stats.presents);
    display.not_ready = 0;
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(5, display.made);

    /* A change while it is not ready keeps the whole old frame, never a
     * part of the new one. */
    display.stamp = 0x3000;
    display.not_ready = 1;
    damage(&strips, 0, 0, WIDTH, 200);
    EXPECT_EQ(3, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(5, display.made);
    EXPECT_EQ(0, display.freed);
    EXPECT_EQ(0x07u, strips.damaged);
    display.not_ready = 0;
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(8, display.made);
    EXPECT_EQ(0x1fu, shown(&display, &overlap));

    /* Hide never leaves a picture behind, ready or not. */
    display.not_ready = 1;
    Focal_PictureStrips_hide(&strips);
    EXPECT_EQ(0, display.live);
    EXPECT_EQ(0, display.unasked_changes);
}

UTEST(strips, a_failed_paint_keeps_the_old_picture)
{
    struct display display;
    struct Focal_PictureStrips strips;
    struct Focal_PictureStripsHost h = host(&display);
    int overlap;
    ASSERT_EQ(0, Focal_PictureStrips_init(&strips, &h, buffer, WIDTH, HEIGHT, ROWS));
    Focal_PictureStrips_show(&strips);
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));

    display.stamp = 0x2000;
    display.fail_paint_at = 96;
    damage(&strips, 0, 90, WIDTH, 200);
    EXPECT_EQ(1, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(1u, strips.stats.paint_failed);
    EXPECT_EQ(0x05u, strips.stats.last_strips);
    EXPECT_EQ(0x02u, strips.damaged);
    EXPECT_EQ(5, display.live);
    EXPECT_EQ(0x1fu, shown(&display, &overlap));
    for (int slot = 0; slot < 256; ++slot)
        if (display.slots[slot].live && display.slots[slot].first_row == 96)
            EXPECT_EQ(96u, display.slots[slot].stamp);

    display.fail_paint_at = -1;
    EXPECT_EQ(0, Focal_PictureStrips_present(&strips));
    EXPECT_EQ(0x02u, strips.stats.last_strips);
    EXPECT_EQ(5, display.live);
    EXPECT_EQ(display.made - display.freed, display.live);
}

UTEST_MAIN()
