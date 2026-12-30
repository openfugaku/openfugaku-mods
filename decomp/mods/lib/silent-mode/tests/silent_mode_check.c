#include "utest.h"
#include "fm_silent_mode.h"

#define KEY     FM_SILENT_MODE_KEY
#define PRESS   FM_SILENT_MODE_PRESS
#define REPEAT  FM_SILENT_MODE_REPEAT
#define RELEASE FM_SILENT_MODE_RELEASE
#define SENSOR  0x2du   /* the eye sensor */
#define SYSTEM  0x804du /* a new exposure */

/* One event, and the caller's part: a switch ends the hold. */
static int event(struct FM_SilentModeHold *state, uint32_t code, unsigned phase, uint32_t ticks)
{
    const int due = FM_SilentMode_hold(state, code, phase, ticks);
    if (due)
        state->armed = 0;
    return due;
}

/* A hold from start, with an event of the given code every 40 ticks; returns how
 * often it switched. */
static int hold(uint32_t start, uint32_t length, uint32_t code)
{
    struct FM_SilentModeHold state = {0};
    int switched = event(&state, KEY, PRESS, start);
    for (uint32_t t = 40; code && t < length; t += 40)
        switched += event(&state, code, code == KEY ? REPEAT : PRESS, start + t);
    return switched + event(&state, KEY, RELEASE, start + length);
}

UTEST(silent_mode, the_key_is_light)
{
    ASSERT_EQ(0x47u, KEY);
}

UTEST(silent_mode, short_press_does_nothing)
{
    static const uint32_t between[] = {0, SYSTEM, KEY, SENSOR};
    for (int i = 0; i < 4; ++i) {
        ASSERT_EQ(0, hold(1000, 5, between[i]));
        ASSERT_EQ(0, hold(1000, 79, between[i]));
        ASSERT_EQ(1, hold(1000, 80, between[i]));
        ASSERT_EQ(1, hold(1000, 500, between[i]));
    }
}

UTEST(silent_mode, switches_during_the_hold_at_an_event_of_the_camera)
{
    struct FM_SilentModeHold state = {0};
    ASSERT_EQ(0, event(&state, KEY, PRESS, 1000));
    ASSERT_EQ(0, event(&state, SYSTEM, PRESS, 1040));
    ASSERT_EQ(0, event(&state, SYSTEM, PRESS, 1079));
    ASSERT_EQ(1, event(&state, SYSTEM, PRESS, 1080));
    ASSERT_EQ(0, event(&state, SYSTEM, PRESS, 1120));
    ASSERT_EQ(0, event(&state, KEY, RELEASE, 1300));
}

UTEST(silent_mode, is_due_again_until_the_caller_has_switched)
{
    struct FM_SilentModeHold state = {0};
    ASSERT_EQ(0, FM_SilentMode_hold(&state, KEY, PRESS, 1000));
    ASSERT_EQ(1, FM_SilentMode_hold(&state, SYSTEM, PRESS, 1090));
    ASSERT_EQ(1, FM_SilentMode_hold(&state, SYSTEM, PRESS, 1130));
    ASSERT_EQ(1, FM_SilentMode_hold(&state, KEY, RELEASE, 1150));
    /* Letting go ends it in any case. */
    ASSERT_EQ(0, FM_SilentMode_hold(&state, SYSTEM, PRESS, 1170));
    ASSERT_EQ(0, FM_SilentMode_hold(&state, KEY, RELEASE, 1300));
}

/* As an X-H2S sent it: LIGHT without repeats, the eye sensor around it. */
UTEST(silent_mode, the_eye_sensor_and_other_keys_change_nothing)
{
    struct FM_SilentModeHold state = {0};
    ASSERT_EQ(0, event(&state, SENSOR, PRESS, 100));
    ASSERT_EQ(0, event(&state, KEY, PRESS, 258));
    ASSERT_EQ(0, event(&state, SENSOR, PRESS, 300));
    ASSERT_EQ(0, event(&state, SENSOR, RELEASE, 367));
    ASSERT_EQ(0, event(&state, 0x2026u, PRESS, 400));
    ASSERT_EQ(0, event(&state, 0, PRESS, 410));
    ASSERT_EQ(0, event(&state, 0x300cu, PRESS, 420)); /* the mode dial */
    ASSERT_EQ(0, event(&state, 0xb000u, PRESS, 430)); /* a touch */
    ASSERT_EQ(1, event(&state, KEY, RELEASE, 983));
}

UTEST(silent_mode, every_hold_switches_again)
{
    struct FM_SilentModeHold state = {0};
    for (uint32_t start = 0; start < 3000; start += 1000) {
        ASSERT_EQ(0, event(&state, KEY, PRESS, start));
        ASSERT_EQ(1, event(&state, KEY, RELEASE, start + 100));
    }
    /* Two short presses do not add up. */
    ASSERT_EQ(0, event(&state, KEY, PRESS, 5000));
    ASSERT_EQ(0, event(&state, KEY, RELEASE, 5050));
    ASSERT_EQ(0, event(&state, SYSTEM, PRESS, 5055));
    ASSERT_EQ(0, event(&state, KEY, PRESS, 5060));
    ASSERT_EQ(0, event(&state, KEY, RELEASE, 5110));
}

UTEST(silent_mode, nothing_happens_without_a_press)
{
    struct FM_SilentModeHold state = {0};
    ASSERT_EQ(0, event(&state, SYSTEM, PRESS, 1000));
    ASSERT_EQ(0, event(&state, 0x8047u, PRESS, 1000));
    ASSERT_EQ(0, event(&state, KEY, REPEAT, 1200));
    ASSERT_EQ(0, event(&state, KEY, RELEASE, 1300));
}

UTEST(silent_mode, tick_counter_wrap)
{
    ASSERT_EQ(0, hold(0u - 40u, 79, SYSTEM));
    ASSERT_EQ(1, hold(0u - 40u, 80, 0));
    ASSERT_EQ(1, hold(0u - 40u, 200, SYSTEM));
}

UTEST(silent_mode, only_manner_is_forced)
{
    for (int setting = -1; setting <= 0xffff; ++setting) {
        int value = 77;
        ASSERT_EQ(0, FM_SilentMode_setting(0, setting, &value));
        ASSERT_EQ(77, value);
        ASSERT_EQ(setting == 0x8f0, FM_SilentMode_setting(1, setting, &value));
        ASSERT_EQ(setting == 0x8f0 ? 1 : 77, value);
    }
}

UTEST(silent_mode, neighbors_and_flash_are_left_alone)
{
    /* LCD brightness, the three flash modes, the saved shutter type. */
    static const int alone[] = {0x8f1, 0xa2a, 0xa2b, 0xa2c, 0x826};
    for (int i = 0; i < 5; ++i) {
        int value = 77;
        ASSERT_EQ(0, FM_SilentMode_setting(1, alone[i], &value));
        ASSERT_EQ(77, value);
    }
}

UTEST(silent_mode, shutter_type)
{
    for (int type = 0; type < 6; ++type) {
        ASSERT_EQ(1, FM_SilentMode_shutterType(1, type));
        ASSERT_EQ(type, FM_SilentMode_shutterType(0, type));
        ASSERT_EQ(type, FM_SilentMode_shutterType(2, type));
        ASSERT_EQ(type, FM_SilentMode_shutterType(-1, type));
    }
    ASSERT_EQ(6, FM_SilentMode_shutterType(1, 6));
    ASSERT_EQ(-1, FM_SilentMode_shutterType(1, -1));
    ASSERT_EQ(0x7fffffff, FM_SilentMode_shutterType(1, 0x7fffffff));
}

UTEST_MAIN()
