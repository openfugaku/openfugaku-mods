#include <limits.h>

#include "utest.h"
#include "fm_auto_min_shutter.h"

UTEST(auto_min_shutter, stock_and_unknown_choices_change_nothing)
{
    static const int neutral[] = {FM_AUTO_MIN_SHUTTER_STOCK, -1, FM_AUTO_MIN_SHUTTER_CHOICES, INT_MIN, INT_MAX};
    static const uint32_t focal[] = {0, 1, 2700, 45000, 0x7fffffffu, 0x80000000u, 0xffffffffu};
    for (int i = 0; i < 5; ++i) {
        for (int k = 0; k < 7; ++k)
            ASSERT_EQ(focal[k], FM_AutoMinShutter_focalLength(neutral[i], focal[k]));
        for (int stock = -128; stock < 128; ++stock)
            ASSERT_EQ(stock, FM_AutoMinShutter_fastest(neutral[i], stock));
    }
}

UTEST(auto_min_shutter, choices_multiply_the_focal_length)
{
    for (int factor = 1; factor <= 4; ++factor) {
        const int choice = FM_AUTO_MIN_SHUTTER_1F_4000 + factor - 1;
        ASSERT_EQ(0u, FM_AutoMinShutter_focalLength(choice, 0));
        ASSERT_EQ(2700u * (uint32_t)factor, FM_AutoMinShutter_focalLength(choice, 2700));
        const uint32_t most = 0x7fffffffu / (uint32_t)factor;
        ASSERT_EQ(most * (uint32_t)factor, FM_AutoMinShutter_focalLength(choice, most));
    }
}

UTEST(auto_min_shutter, a_huge_focal_length_stops_at_the_largest_value)
{
    for (int choice = FM_AUTO_MIN_SHUTTER_2F; choice < FM_AUTO_MIN_SHUTTER_CHOICES; ++choice) {
        const uint32_t most = 0x7fffffffu / (uint32_t)choice; /* the factor is the choice's number */
        ASSERT_EQ(0x7fffffffu, FM_AutoMinShutter_focalLength(choice, most + 1u));
        ASSERT_EQ(0x7fffffffu, FM_AutoMinShutter_focalLength(choice, 0x80000000u));
        ASSERT_EQ(0x7fffffffu, FM_AutoMinShutter_focalLength(choice, 0xffffffffu));
    }
}

UTEST(auto_min_shutter, choices_raise_the_fastest_speed_and_never_lower_it)
{
    for (int choice = FM_AUTO_MIN_SHUTTER_1F_4000; choice < FM_AUTO_MIN_SHUTTER_CHOICES; ++choice) {
        ASSERT_EQ(120, FM_AutoMinShutter_fastest(choice, 90));
        ASSERT_EQ(120, FM_AutoMinShutter_fastest(choice, -1));
        ASSERT_EQ(120, FM_AutoMinShutter_fastest(choice, 120));
        ASSERT_EQ(127, FM_AutoMinShutter_fastest(choice, 127));
    }
}

UTEST_MAIN()
