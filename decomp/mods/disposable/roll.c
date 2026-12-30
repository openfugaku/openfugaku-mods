#include "roll.h"

/* STAMP: CURRENT SETTING OFF ON; GRAIN: CURRENT SETTING OFF WEAK STRONG;
 * LEAKS: CURRENT SETTING OFF LOW HIGH; BORDER: CURRENT SETTING OFF
 * NEGATIVE SLIDE INSTANT THIN; FOCUS: AF / MF, ZONE; ZONE: four stops;
 * SCREEN: OFF ON; STYLE; WIND: OFF ON; COLOR: LIGHT DARK; LIVE: OFF VIEWFINDER FULL. */
const unsigned char roll_option_counts[ROLL_OPTIONS] = {3, 4, 4, 6, 2, 4, 2, 2, 2, 2, 3};

int roll_valid_size(int size)
{
    return size == 0 || size == 12 || size == 24 || size == 27 || size == 36 || size == 72;
}

int roll_active(const struct roll *roll)
{
    return roll->left > 0 && roll->size > 0;
}

int roll_running(const struct roll *roll)
{
    return roll_active(roll) && !roll->paused;
}

int roll_settle(struct roll *roll)
{
    if (roll->size || roll->left <= 0) return 0;
    roll->left = roll->unwound = roll->paused = 0;
    roll_wind_reset(roll);
    return 1;
}

void roll_start(struct roll *roll)
{
    if (roll->size == 0) roll->size = ROLL_DEFAULT;
    roll->paused = roll->unwound = 0;       /* a fresh roll is wound */
    roll_wind_reset(roll);
    roll->left = roll->test_size > 0 && roll->test_size <= ROLL_MAX ? roll->test_size : roll->size;
}

enum roll_shot roll_shot(struct roll *roll)
{
    int left;
    do {
        left = roll->left;
        if (!roll_running(roll) || left <= 0) return ROLL_SHOT_NONE;
    } while (!__sync_bool_compare_and_swap(&roll->left, left, left - 1));
    return left == 1 ? ROLL_SHOT_FINISHED : ROLL_SHOT_COUNTED;
}

void roll_reset(struct roll *roll)
{
    int i;
    roll->left = roll->paused = roll->unwound = 0;
    roll_wind_reset(roll);
    for (i = 0; i < ROLL_EFFECTS; ++i) roll->options[i] = 0;
    for (i = 0; i < ROLL_FILE; ++i) roll->look[i] = 0;
    roll->slot = roll->diptych = 0;
}

int roll_pause(struct roll *roll, bool pause)
{
    if (!roll_active(roll) || (roll->paused != 0) == pause) return 0;
    roll->paused = pause;
    roll_wind_reset(roll);
    return 1;
}

int roll_playback_locked(const struct roll *roll)
{
    return roll_running(roll);   /* a paused roll is the normal camera */
}

int roll_override(const struct roll *roll, int option)
{
    int value;
    if (option < 0 || option >= ROLL_EFFECTS || !roll_running(roll)) return 0;
    value = roll->options[option];
    return value > 0 && value < roll_option_counts[option] ? value : 0;
}

int roll_winds(const struct roll *roll)
{
    return roll_running(roll) && roll->options[ROLL_WIND] && roll->winder;
}

int roll_wind_blocks(const struct roll *roll)
{
    return roll_winds(roll) && (roll->unwound || roll->wind_pending == 1);
}

void roll_wind_after_shot(struct roll *roll, int pair_open)
{
    int pending = roll->wind_pending;
    roll->wind_pending = 0;
    roll->unwound = roll_winds(roll) && (roll->unwound || (!pair_open && pending != 2));
    /* Clicks made while the shot was pending go on counting toward its wind. */
    if (pending != 1 || !roll->unwound) roll->wind_clicks = 0;
}

int roll_wind_click(struct roll *roll)
{
    if (!roll_wind_blocks(roll) || ++roll->wind_clicks < ROLL_WIND_CLICKS) return 0;
    roll->wind_clicks = roll->unwound = 0;
    if (roll->wind_pending) roll->wind_pending = 2;   /* wound ahead of the pending shot's count */
    return 1;
}

int roll_wind_shot_pending(struct roll *roll)
{
    if (!roll_winds(roll) || roll->unwound || roll->wind_pending == 1) return 0;
    roll->wind_clicks = 0;
    roll->wind_pending = 1;
    return 1;
}

void roll_wind_shot_dropped(struct roll *roll)
{
    int pending = __sync_lock_test_and_set(&roll->wind_pending, 0);
    if (pending == 1) roll->wind_clicks = 0;
}

void roll_wind_reset(struct roll *roll)
{
    roll->wind_clicks = roll->wind_pending = 0;
}
