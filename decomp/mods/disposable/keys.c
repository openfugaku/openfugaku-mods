#include "keys.h"

static unsigned int taken_bit(enum roll_key key) { return 1u << key; }

/* The later phases of a key go where its press went. */
static bool taken_with_press(struct roll_keys *keys, enum roll_key key, enum roll_key_phase phase)
{
    const bool taken = (keys->taken & taken_bit(key)) != 0;
    if (phase == ROLL_KEY_RELEASE) keys->taken &= ~taken_bit(key);
    return taken;
}

static void play(const struct roll *roll, struct roll_keys *keys, const struct roll_scene *scene,
                 struct roll_key_answer *answer)
{
    if (scene->playback || (!scene->unread && !roll_playback_locked(roll))) return;
    if (!scene->unread) answer->notice = NOTICE_BLOCKED;
    answer->take = true;
    keys->taken |= taken_bit(ROLL_KEY_PLAY);
}

static void back(const struct roll *roll, enum roll_key_phase phase, const struct roll_scene *scene,
                 struct roll_key_answer *answer)
{
    if (phase == ROLL_KEY_PRESS)
        answer->hold_begins = roll_running(roll) && scene->shooting && !scene->menu;
    else if (phase == ROLL_KEY_RELEASE)
        answer->hold_ends = true;
}

static void wind(struct roll *roll, struct roll_keys *keys, enum roll_key key, const struct roll_scene *scene,
                 struct roll_key_answer *answer)
{
    const bool shutter = key == ROLL_KEY_SHUTTER;
    if (!roll_winds(roll) || !scene->shooting) return;
    if (shutter && scene->series) {
        answer->notice = NOTICE_DRIVE;
    } else if (!roll_wind_blocks(roll)) {
        if (shutter) answer->shot_pending = roll_wind_shot_pending(roll) != 0;
        return;
    } else if (shutter) {
        answer->notice = NOTICE_WIND;
    } else {
        if (scene->menu) return;            /* the dial belongs to a menu while one is open */
        answer->clicked = true;
        answer->changed = roll_wind_click(roll) != 0;
    }
    answer->take = true;
    keys->taken |= taken_bit(key);
}

struct roll_key_answer roll_key(struct roll *roll, struct roll_keys *keys, enum roll_key key,
                                enum roll_key_phase phase, const struct roll_scene *scene)
{
    struct roll_key_answer answer = {0};
    if (key == ROLL_KEY_OTHER) return answer;
    if (key == ROLL_KEY_BACK) {
        back(roll, phase, scene, &answer);
        return answer;
    }
    if (phase != ROLL_KEY_PRESS) {
        answer.take = taken_with_press(keys, key, phase);
        return answer;
    }
    keys->taken &= ~taken_bit(key);     /* a release that never came decides nothing for this press */
    if (key == ROLL_KEY_PLAY) play(roll, keys, scene, &answer);
    else wind(roll, keys, key, scene, &answer);
    return answer;
}
