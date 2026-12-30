/* The rules of a roll: its count, WIND, and what each key does in it. */
#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "keys.h"

static struct roll new_roll(int size)
{
    struct roll roll = {.size = size, .winder = 1};
    roll_start(&roll);
    return roll;
}

static void count(void)
{
    struct roll roll = {0};
    assert(!roll_active(&roll) && roll_shot(&roll) == ROLL_SHOT_NONE);
    assert(!roll_valid_size(30) && roll_valid_size(12) && roll_valid_size(72));
    roll_start(&roll);                                  /* with OFF chosen: 24 */
    assert(roll.size == 24 && roll.left == 24 && roll_playback_locked(&roll));
    assert(roll_shot(&roll) == ROLL_SHOT_COUNTED && roll.left == 23);
    roll.size = 36;                                     /* the next roll's; this one goes on */
    assert(roll.left == 23 && roll_running(&roll));
    roll.left = 1;
    assert(roll_shot(&roll) == ROLL_SHOT_FINISHED && roll.left == 0);
    assert(!roll_playback_locked(&roll) && roll_shot(&roll) == ROLL_SHOT_NONE);
    roll.test_size = 2;
    roll_start(&roll);
    assert(roll.left == 2);
    roll.test_size = 99;                                /* beyond a roll: the size */
    roll.size = 72;
    roll_start(&roll);
    assert(roll.left == 72);
}

static void off(void)
{
    struct roll roll = new_roll(24);
    roll.left = 9;
    roll.unwound = 1;
    assert(!roll_settle(&roll));
    roll.size = 0;                                      /* the cursor passes OFF */
    assert(!roll_active(&roll) && !roll_playback_locked(&roll) && roll_shot(&roll) == ROLL_SHOT_NONE);
    roll.size = 24;                                     /* and comes back */
    assert(roll_running(&roll) && roll.left == 9);
    roll.size = 0;                                      /* the menu closes with OFF */
    assert(roll_settle(&roll) && !roll.left && !roll.unwound && !roll_settle(&roll));
    roll.size = 24;
    assert(!roll_active(&roll));
}

static void pause_and_reset(void)
{
    struct roll roll = new_roll(27);
    roll.options[ROLL_STAMP] = 2;
    roll.options[ROLL_GRAIN] = 9;
    roll.options[ROLL_WIND] = 1;
    roll.slot = 4;
    assert(roll_override(&roll, ROLL_STAMP) == 2 && !roll_override(&roll, ROLL_GRAIN) &&
           !roll_override(&roll, ROLL_FOCUS));
    assert(!roll_pause(&roll, false) && roll_pause(&roll, true) && !roll_pause(&roll, true));
    assert(roll_active(&roll) && !roll_running(&roll) && !roll_playback_locked(&roll));
    assert(roll_shot(&roll) == ROLL_SHOT_NONE && roll.left == 27 && !roll_override(&roll, ROLL_STAMP));
    assert(roll_pause(&roll, false) && roll_running(&roll));
    roll_reset(&roll);
    assert(!roll.left && !roll.slot && !roll.options[ROLL_STAMP] && roll.size == 27 && roll.options[ROLL_WIND] == 1);
    assert(!roll_pause(&roll, true));
    roll.left = 5;
    roll.paused = 1;
    roll_start(&roll);                                  /* a new roll runs */
    assert(roll_running(&roll) && roll.left == 27);
}

static void shoot(struct roll *roll, int pair_open)
{
    assert(roll_shot(roll) != ROLL_SHOT_NONE);
    roll_wind_after_shot(roll, pair_open);
}

static void wind_film(struct roll *roll)
{
    int i;
    for (i = 1; i < ROLL_WIND_CLICKS; ++i) assert(!roll_wind_click(roll) && roll_wind_blocks(roll));
    assert(roll_wind_click(roll) && !roll_wind_blocks(roll) && !roll->wind_clicks);
}

static void wind(void)
{
    struct roll roll = new_roll(12);
    roll.options[ROLL_WIND] = 1;
    assert(!roll_wind_blocks(&roll) && !roll_wind_click(&roll));       /* a fresh roll is wound */
    shoot(&roll, 0);
    assert(roll_wind_blocks(&roll) && roll.unwound);
    assert(!roll_wind_click(&roll) && roll.wind_clicks == 1);
    roll_wind_reset(&roll);                                             /* too slow: the clicks start over */
    wind_film(&roll);
    shoot(&roll, 1);                                                    /* a DIPTYCH pair rides on one wind */
    assert(!roll_wind_blocks(&roll));
    shoot(&roll, 0);
    assert(roll_wind_blocks(&roll));
    assert(roll_pause(&roll, true) && !roll_wind_blocks(&roll) && roll.unwound);
    assert(roll_pause(&roll, false) && roll_wind_blocks(&roll));
    shoot(&roll, 1);                                                    /* a picture that got through */
    assert(roll.unwound);
    roll.left = 1;
    shoot(&roll, 0);
    assert(!roll.unwound);
    /* A full press went through: unwound until its picture is counted. */
    roll_start(&roll);
    assert(roll_wind_shot_pending(&roll) && roll_wind_blocks(&roll) && !roll.unwound && !roll_wind_shot_pending(&roll));
    assert(!roll_wind_click(&roll));
    shoot(&roll, 0);
    assert(roll.unwound && roll.wind_clicks == 1 && !roll.wind_pending);
    roll.unwound = roll.wind_clicks = 0;
    assert(roll_wind_shot_pending(&roll));                              /* wound before the count */
    wind_film(&roll);
    shoot(&roll, 0);
    assert(!roll.unwound && !roll.wind_pending);
    assert(roll_wind_shot_pending(&roll) && !roll_wind_click(&roll));   /* no picture came */
    roll_wind_shot_dropped(&roll);
    assert(!roll_wind_blocks(&roll) && !roll.wind_clicks);
    /* WIND OFF, and a body without a dial, never block. */
    roll.unwound = 1;
    roll.options[ROLL_WIND] = 0;
    assert(!roll_wind_blocks(&roll) && !roll_wind_shot_pending(&roll));
    roll.options[ROLL_WIND] = 1;
    roll.winder = 0;
    assert(!roll_wind_blocks(&roll) && !roll_wind_shot_pending(&roll));
    shoot(&roll, 0);
    assert(!roll.unwound);
}

static const struct roll_scene display = {.shooting = true};
static struct roll_keys held;

static struct roll_key_answer press(struct roll *roll, enum roll_key key, struct roll_scene scene)
{
    return roll_key(roll, &held, key, ROLL_KEY_PRESS, &scene);
}
static bool release(struct roll *roll, enum roll_key key)
{
    return roll_key(roll, &held, key, ROLL_KEY_RELEASE, &display).take;
}

static void playback(void)
{
    struct roll roll = {0};
    struct roll_scene scene = display;
    struct roll_key_answer answer = press(&roll, ROLL_KEY_PLAY, scene);
    assert(!answer.take && !release(&roll, ROLL_KEY_PLAY));
    scene.unread = true;                                /* the SD card's roll is not known yet */
    answer = press(&roll, ROLL_KEY_PLAY, scene);
    assert(answer.take && answer.notice == NOTICE_NONE && release(&roll, ROLL_KEY_PLAY));
    roll = new_roll(24);
    answer = press(&roll, ROLL_KEY_PLAY, display);
    assert(answer.take && answer.notice == NOTICE_BLOCKED);
    assert(roll_key(&roll, &held, ROLL_KEY_PLAY, ROLL_KEY_REPEAT, &display).take);
    roll.left = 0;                                      /* finished with the key down: its release is not stock's */
    assert(release(&roll, ROLL_KEY_PLAY) && !release(&roll, ROLL_KEY_PLAY));
    roll = new_roll(24);
    scene = (struct roll_scene){.playback = true, .unread = true};
    assert(!press(&roll, ROLL_KEY_PLAY, scene).take);   /* open playback can be left */
    (void)roll_pause(&roll, true);
    assert(!press(&roll, ROLL_KEY_PLAY, display).take);
}

static void hold(void)
{
    struct roll roll = new_roll(24);
    struct roll_scene menu = {.shooting = true, .menu = true};
    struct roll_key_answer answer = press(&roll, ROLL_KEY_BACK, display);
    assert(!answer.take && answer.hold_begins);
    answer = roll_key(&roll, &held, ROLL_KEY_BACK, ROLL_KEY_RELEASE, &display);
    assert(!answer.take && answer.hold_ends);
    assert(!press(&roll, ROLL_KEY_BACK, menu).hold_begins);
    (void)roll_pause(&roll, true);
    assert(!press(&roll, ROLL_KEY_BACK, display).hold_begins);
}

static void shutter_and_dial(void)
{
    struct roll roll = new_roll(24);
    struct roll_scene series = {.shooting = true, .series = true}, menu = {.shooting = true, .menu = true};
    struct roll_key_answer answer;
    assert(!press(&roll, ROLL_KEY_SHUTTER, series).take);               /* WIND OFF */
    roll.options[ROLL_WIND] = 1;
    answer = press(&roll, ROLL_KEY_SHUTTER, series);
    assert(answer.take && answer.notice == NOTICE_DRIVE && !roll.wind_pending && release(&roll, ROLL_KEY_SHUTTER));
    answer = press(&roll, ROLL_KEY_SHUTTER, display);                   /* the first picture */
    assert(!answer.take && answer.shot_pending && !release(&roll, ROLL_KEY_SHUTTER));
    shoot(&roll, 0);
    answer = press(&roll, ROLL_KEY_SHUTTER, display);
    assert(answer.take && answer.notice == NOTICE_WIND && !answer.shot_pending);
    assert(release(&roll, ROLL_KEY_SHUTTER));
    assert(!press(&roll, ROLL_KEY_DIAL_LEFT, menu).take);               /* a menu's dial */
    answer = press(&roll, ROLL_KEY_DIAL_LEFT, display);
    assert(answer.take && answer.clicked && !answer.changed && release(&roll, ROLL_KEY_DIAL_LEFT));
    assert(press(&roll, ROLL_KEY_DIAL_RIGHT, display).take);            /* either way */
    answer = press(&roll, ROLL_KEY_DIAL_RIGHT, display);
    assert(answer.take && answer.changed && !roll_wind_blocks(&roll) && release(&roll, ROLL_KEY_DIAL_RIGHT));
    assert(!press(&roll, ROLL_KEY_DIAL_RIGHT, display).take);           /* wound: stock's dial again */
    assert(!press(&roll, ROLL_KEY_OTHER, display).take);
}

int main(void)
{
    count();
    off();
    pause_and_reset();
    wind();
    playback();
    hold();
    shutter_and_dial();
    return 0;
}
