/* The button whose hold opened its function list chooses nothing there until
 * it has been let go (xpp/held_list.h). */
#include "held_list.h"
#include "utest.h"

enum { R = XPP_KEY_CMD_PUSH_REAR_DIAL };

static struct XppHeldList held_open(void)
{
    struct XppHeldList held = {0};
    xpp_held_list_key(&held, XPP_HELD_LIST_SHOOTING, R, X70_MENU_KEY_PRESS, 0);
    return held;
}

#define IN_LIST(key, phase, now) xpp_held_list_key(&held, XPP_HELD_LIST_OPEN, (key), (phase), (now))

UTEST(held_list, a_press_after_letting_go_chooses)
{
    struct XppHeldList held = held_open();
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_RELEASE, 2000));
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_PRESS, 2000 + XPP_HELD_LIST_SETTLE_MS));
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_RELEASE, 2400));
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_PRESS, 2410));
}

UTEST(held_list, a_slipped_contact_is_still_the_hold)
{
    struct XppHeldList held = held_open();
    unsigned int at;
    for (at = 2000; at < 5000; at += 500) {
        EXPECT_EQ(at != 2000, IN_LIST(R, X70_MENU_KEY_RELEASE, at));
        EXPECT_EQ(1, IN_LIST(R, X70_MENU_KEY_PRESS, at + 40));
        EXPECT_EQ(1, IN_LIST(R, X70_MENU_KEY_REPEAT, at + 140));
    }
    EXPECT_EQ(1, IN_LIST(R, X70_MENU_KEY_RELEASE, 6000));
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_PRESS, 6500));
}

UTEST(held_list, a_press_without_a_release_is_the_hold)
{
    struct XppHeldList held = held_open();
    EXPECT_EQ(1, IN_LIST(R, X70_MENU_KEY_PRESS, 9000));
}

UTEST(held_list, a_detent_during_the_hold_does_not_end_it)
{
    struct XppHeldList held = held_open();
    xpp_held_list_key(&held, XPP_HELD_LIST_SHOOTING, XPP_KEY_CMD2_R, X70_MENU_KEY_PRESS, 100);
    xpp_held_list_key(&held, XPP_HELD_LIST_SHOOTING, 0x8034, X70_MENU_KEY_PRESS, 1000);
    EXPECT_EQ(1, IN_LIST(R, X70_MENU_KEY_PRESS, 2000));
}

UTEST(held_list, other_keys_and_screens_are_untouched)
{
    struct XppHeldList held = held_open();
    EXPECT_EQ(0, IN_LIST(XPP_KEY_EXE_M, X70_MENU_KEY_PRESS, 2000));
    EXPECT_EQ(0, IN_LIST(XPP_KEY_DOWN, X70_MENU_KEY_PRESS, 2000));
    EXPECT_EQ(0, xpp_held_list_key(&held, XPP_HELD_LIST_ELSEWHERE, R, X70_MENU_KEY_PRESS, 2000));
    /* A short press opens no list: a list reached later takes the button. */
    held = held_open();
    xpp_held_list_key(&held, XPP_HELD_LIST_SHOOTING, R, X70_MENU_KEY_RELEASE, 200);
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_PRESS, 300));
}

UTEST(held_list, a_release_on_another_screen_ends_the_hold)
{
    struct XppHeldList held = held_open();
    EXPECT_EQ(0, xpp_held_list_key(&held, XPP_HELD_LIST_ELSEWHERE, R, X70_MENU_KEY_RELEASE, 2000));
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_PRESS, 2000 + XPP_HELD_LIST_SETTLE_MS));
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_RELEASE, 2400));
}

UTEST(held_list, a_slip_between_screens_is_still_the_hold)
{
    struct XppHeldList held = held_open();
    EXPECT_EQ(0, xpp_held_list_key(&held, XPP_HELD_LIST_ELSEWHERE, R, X70_MENU_KEY_RELEASE, 2000));
    EXPECT_EQ(1, IN_LIST(R, X70_MENU_KEY_PRESS, 2040));
    EXPECT_EQ(1, IN_LIST(R, X70_MENU_KEY_RELEASE, 3000));
    EXPECT_EQ(0, IN_LIST(R, X70_MENU_KEY_PRESS, 3500));
}

UTEST_MAIN();
