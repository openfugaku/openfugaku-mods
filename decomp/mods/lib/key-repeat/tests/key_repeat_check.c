#include "utest.h"
#include "fm_key_repeat.h"

static int faster(uint32_t mode)
{
    return mode == FM_KEY_REPEAT_MENU || mode == FM_KEY_REPEAT_PLAY || mode == FM_KEY_REPEAT_MULTI_MICRO;
}

/* First in the file: the state after a start. */
UTEST(key_repeat, fast_after_a_start)
{
    ASSERT_EQ(1, FM_KeyRepeat_fast());
}

UTEST(key_repeat, mode_numbers_are_stocks)
{
    ASSERT_EQ(0, FM_KEY_REPEAT_NORMAL);
    ASSERT_EQ(1, FM_KEY_REPEAT_PLAY);
    ASSERT_EQ(5, FM_KEY_REPEAT_MULTI_MICRO);
    ASSERT_EQ(8, FM_KEY_REPEAT_FOCUS_AREA);
    ASSERT_EQ(9, FM_KEY_REPEAT_MENU);
}

UTEST(key_repeat, stocks_times_are_halved)
{
    ASSERT_EQ(250, FM_KeyRepeat_delay(FM_KEY_REPEAT_MENU, 500));
    ASSERT_EQ(45, FM_KeyRepeat_interval(FM_KEY_REPEAT_MENU, 90));
    ASSERT_EQ(300, FM_KeyRepeat_delay(FM_KEY_REPEAT_PLAY, 600));
    ASSERT_EQ(100, FM_KeyRepeat_interval(FM_KEY_REPEAT_PLAY, 200));
    ASSERT_EQ(250, FM_KeyRepeat_delay(FM_KEY_REPEAT_MULTI_MICRO, 500));
    ASSERT_EQ(37, FM_KeyRepeat_interval(FM_KEY_REPEAT_MULTI_MICRO, 75));
}

UTEST(key_repeat, limits)
{
    static const int delay[][2] = {{-1, -1}, {0, 0}, {90, 90}, {125, 125}, {126, 125}, {250, 125}, {252, 126}};
    static const int interval[][2] = {{-1, -1}, {0, 0}, {20, 20}, {25, 25}, {26, 25}, {50, 25}, {52, 26}};
    for (int i = 0; i < 7; ++i) {
        ASSERT_EQ(delay[i][1], FM_KeyRepeat_delay(FM_KEY_REPEAT_MENU, delay[i][0]));
        ASSERT_EQ(interval[i][1], FM_KeyRepeat_interval(FM_KEY_REPEAT_MENU, interval[i][0]));
    }
}

UTEST(key_repeat, other_screens_keep_stocks_times)
{
    for (uint32_t mode = 0; mode < 20; ++mode)
        for (int ms = -5; ms <= 2000; ++ms) {
            if (faster(mode))
                continue;
            ASSERT_EQ(ms, FM_KeyRepeat_delay(mode, ms));
            ASSERT_EQ(ms, FM_KeyRepeat_interval(mode, ms));
        }
    ASSERT_EQ(1000, FM_KeyRepeat_delay(0xffffffffu, 1000));
}

UTEST(key_repeat, never_longer_than_stock_and_never_zero)
{
    for (int ms = 1; ms <= 6400; ++ms) {
        const int delay = FM_KeyRepeat_delay(FM_KEY_REPEAT_PLAY, ms);
        const int interval = FM_KeyRepeat_interval(FM_KEY_REPEAT_PLAY, ms);
        ASSERT_TRUE(delay > 0 && delay <= ms);
        ASSERT_TRUE(interval > 0 && interval <= ms);
    }
}

UTEST(key_repeat, switched_off_is_stock)
{
    FM_KeyRepeat_setFast(0);
    ASSERT_EQ(0, FM_KeyRepeat_fast());
    for (uint32_t mode = 0; mode < 12; ++mode) {
        ASSERT_EQ(500, FM_KeyRepeat_delay(mode, 500));
        ASSERT_EQ(90, FM_KeyRepeat_interval(mode, 90));
    }
    FM_KeyRepeat_setFast(7);
    ASSERT_EQ(1, FM_KeyRepeat_fast());
    ASSERT_EQ(250, FM_KeyRepeat_delay(FM_KEY_REPEAT_MENU, 500));
}

UTEST_MAIN()
