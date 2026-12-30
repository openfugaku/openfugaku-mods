/* Which walks may switch stock between the shooting mode and SET UP (xpp/tab_walk.h). */
#include "tab_walk.h"
#include "utest.h"

enum { FOLLOWS_PAGE, OPENS_STOCK_ROW };
enum { TO_SHOOTING_TAB, TO_SETUP };

/* With the direct switch no key is lost, so stock follows the page into SET UP. */
UTEST(tab_walk, following_the_page_enters_setup_only_by_the_direct_switch)
{
#ifdef XPP_FOCAL_DIRECT_MODE_SWITCH
    EXPECT_FALSE(FM_XppFocal_walkRefused(FOLLOWS_PAGE, TO_SETUP, XPP_UI_MODE_REC));
#else
    EXPECT_TRUE(FM_XppFocal_walkRefused(FOLLOWS_PAGE, TO_SETUP, XPP_UI_MODE_REC));
#endif
}

UTEST(tab_walk, only_a_page_of_the_other_mode_crosses)
{
    EXPECT_TRUE(FM_XppFocal_modeCrosses(TO_SETUP, XPP_UI_MODE_REC));
    EXPECT_FALSE(FM_XppFocal_modeCrosses(TO_SETUP, XPP_UI_MODE_SETUP_REC));
    EXPECT_TRUE(FM_XppFocal_modeCrosses(TO_SHOOTING_TAB, XPP_UI_MODE_SETUP_REC));
    EXPECT_FALSE(FM_XppFocal_modeCrosses(TO_SHOOTING_TAB, XPP_UI_MODE_REC));
}

UTEST(tab_walk, a_stock_setup_screen_opens_from_either_mode)
{
    EXPECT_FALSE(FM_XppFocal_walkRefused(OPENS_STOCK_ROW, TO_SETUP, XPP_UI_MODE_REC));
    EXPECT_FALSE(FM_XppFocal_walkRefused(OPENS_STOCK_ROW, TO_SETUP, XPP_UI_MODE_SETUP_REC));
}

/* Stock hides all shooting tabs in SET UP mode. The walk must bring it back. */
UTEST(tab_walk, the_way_back_to_shooting_is_open)
{
    EXPECT_FALSE(FM_XppFocal_walkRefused(FOLLOWS_PAGE, TO_SHOOTING_TAB, XPP_UI_MODE_SETUP_REC));
    EXPECT_FALSE(FM_XppFocal_walkRefused(OPENS_STOCK_ROW, TO_SHOOTING_TAB, XPP_UI_MODE_SETUP_REC));
    EXPECT_FALSE(FM_XppFocal_walkRefused(FOLLOWS_PAGE, TO_SHOOTING_TAB, XPP_UI_MODE_REC));
}

UTEST(tab_walk, moving_within_setup_is_open)
{
    EXPECT_FALSE(FM_XppFocal_walkRefused(FOLLOWS_PAGE, TO_SETUP, XPP_UI_MODE_SETUP_REC));
}

UTEST_MAIN()
