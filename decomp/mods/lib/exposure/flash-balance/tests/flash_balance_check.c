#include <limits.h>
#include <string.h>

#include "utest.h"
#include "fm_flash_balance.h"

static const struct FM_FlashStill sunset = {.on = true, .background = -3, .slowest_shutter = 60, .faces = true};

static struct FM_FlashShot built_in(void)
{
    return (struct FM_FlashShot){.unit = FM_FlashUnit_CAMERA_SET, .power = FM_FlashPower_METERED,
                                 .automatic_shutter = true};
}

UTEST(flash_balance, background_moves_and_the_flash_stays_metered)
{
    struct FM_FlashShot shot = built_in();
    ASSERT_TRUE(FM_FlashBalance_apply(&shot, &sunset));
    ASSERT_EQ(-3, shot.exposure);
    ASSERT_EQ(0, shot.flash_exposure);
    ASSERT_EQ((int)FM_FlashPower_METERED, (int)shot.power);
    ASSERT_TRUE(shot.slow_sync);
}

UTEST(flash_balance, keeps_the_owners_exposure_and_drops_their_flash_compensation)
{
    struct FM_FlashShot shot = built_in();
    shot.exposure = 2;
    shot.flash_exposure = -4;
    shot.power = FM_FlashPower_MANUAL;
    ASSERT_TRUE(FM_FlashBalance_apply(&shot, &sunset));
    ASSERT_EQ(-1, shot.exposure);
    ASSERT_EQ(0, shot.flash_exposure);
    ASSERT_EQ((int)FM_FlashPower_METERED, (int)shot.power);
}

UTEST(flash_balance, stays_in_the_cameras_range)
{
    static const int far[] = {INT_MIN, -100, INT_MAX, 100};
    for (int i = 0; i < 4; ++i) {
        struct FM_FlashShot shot = built_in();
        shot.exposure = far[i];
        ASSERT_TRUE(FM_FlashBalance_apply(&shot, &(struct FM_FlashStill){.on = true, .background = far[i]}));
        ASSERT_EQ(far[i] < 0 ? -FM_FLASH_BALANCE_MOST : FM_FLASH_BALANCE_MOST, shot.exposure);
    }
}

UTEST(flash_balance, a_chosen_shutter_speed_keeps_its_sync)
{
    struct FM_FlashShot shot = built_in();
    shot.automatic_shutter = false;
    ASSERT_TRUE(FM_FlashBalance_apply(&shot, &sunset));
    ASSERT_FALSE(shot.slow_sync);
}

UTEST(flash_balance, without_a_metered_flash_nothing_changes)
{
    static const struct { enum FM_FlashUnit unit; enum FM_FlashPower power; } none[] = {
        {FM_FlashUnit_NONE, FM_FlashPower_METERED},      {FM_FlashUnit_NONE, FM_FlashPower_MANUAL},
        {FM_FlashUnit_CAMERA_SET, FM_FlashPower_OTHER},  {FM_FlashUnit_SET_ON_FLASH, FM_FlashPower_MANUAL},
        {FM_FlashUnit_SET_ON_FLASH, FM_FlashPower_OTHER},
    };
    for (int i = 0; i < 5; ++i) {
        struct FM_FlashShot shot = built_in(), before;
        shot.unit = none[i].unit;
        shot.power = none[i].power;
        shot.exposure = 1;
        shot.flash_exposure = -2;
        before = shot;
        ASSERT_FALSE(FM_FlashBalance_apply(&shot, &sunset));
        ASSERT_EQ(0, memcmp(&before, &shot, sizeof shot));
    }
}

UTEST(flash_balance, off_changes_nothing)
{
    struct FM_FlashShot shot = built_in(), before = shot;
    ASSERT_FALSE(FM_FlashBalance_apply(&shot, &(struct FM_FlashStill){.background = -3, .slowest_shutter = 60, .faces = true}));
    ASSERT_EQ(0, memcmp(&before, &shot, sizeof shot));
}

UTEST(flash_balance, auto_iso_keeps_the_shutter_fast_enough_for_people)
{
    static const struct { int owner, used; } limits[] = {{0, 60}, {15, 60}, {60, 60}, {250, 250}};
    for (int i = 0; i < 4; ++i) {
        struct FM_FlashShot shot = built_in();
        shot.automatic_sensitivity = true;
        shot.slowest_shutter = limits[i].owner;
        ASSERT_TRUE(FM_FlashBalance_apply(&shot, &sunset));
        ASSERT_EQ(limits[i].used, shot.slowest_shutter);
    }
}

UTEST(flash_balance, a_fixed_iso_or_a_chosen_shutter_speed_has_no_limit)
{
    struct FM_FlashShot fixed = built_in(), chosen = built_in();
    ASSERT_TRUE(FM_FlashBalance_apply(&fixed, &sunset));
    ASSERT_EQ(0, fixed.slowest_shutter);
    chosen.automatic_sensitivity = true;
    chosen.automatic_shutter = false;
    ASSERT_TRUE(FM_FlashBalance_apply(&chosen, &sunset));
    ASSERT_EQ(0, chosen.slowest_shutter);
}

UTEST(flash_balance, autofocus_looks_for_faces_and_manual_focus_stays)
{
    struct FM_FlashShot automatic = built_in(), manual = built_in();
    automatic.autofocus = true;
    ASSERT_TRUE(FM_FlashBalance_apply(&automatic, &sunset));
    ASSERT_TRUE(automatic.faces && automatic.eyes && automatic.focus_first);
    ASSERT_TRUE(FM_FlashBalance_apply(&manual, &sunset));
    ASSERT_FALSE(manual.faces || manual.eyes || manual.focus_first);
}

UTEST(flash_balance, without_a_background_level_the_flash_is_still_metered)
{
    struct FM_FlashShot shot = built_in();
    shot.exposure = -1;
    shot.flash_exposure = 2;
    ASSERT_TRUE(FM_FlashBalance_apply(&shot, &(struct FM_FlashStill){.on = true}));
    ASSERT_EQ(-1, shot.exposure);
    ASSERT_EQ(0, shot.flash_exposure);
    ASSERT_TRUE(shot.slow_sync);
}

UTEST_MAIN()
