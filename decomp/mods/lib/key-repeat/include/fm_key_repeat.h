/* How long a held key waits before it repeats, and between two repeats: which
 * screens get shorter times, and how short. See README.md. */
#ifndef FM_KEY_REPEAT_H
#define FM_KEY_REPEAT_H

#include <stdint.h>

/* Stock's kinds of screen, by its own names (UI_REPEAT_...). */
enum FM_KeyRepeatMode {
    FM_KEY_REPEAT_NORMAL, /* the shooting screen */
    FM_KEY_REPEAT_PLAY,
    FM_KEY_REPEAT_FAST_PLAY, /* one tick already */
    FM_KEY_REPEAT_PREVIEW,
    FM_KEY_REPEAT_DPS,
    FM_KEY_REPEAT_MULTI_MICRO, /* playback's small pictures */
    FM_KEY_REPEAT_INTERVAL,
    FM_KEY_REPEAT_PANO_SCROLL,
    FM_KEY_REPEAT_FOCUS_AREA,
    FM_KEY_REPEAT_MENU
};

/* The shortest times this library makes. Stock's own shorter times stay. */
#define FM_KEY_REPEAT_MIN_DELAY_MS 125
#define FM_KEY_REPEAT_MIN_INTERVAL_MS 25 /* one tick of stock's key scanner */

/* The switch: 1 after every start. It lives in RAM only. From any task. A change
 * counts from the next time stock sets the times: when the kind of screen changes. */
int FM_KeyRepeat_fast(void);
void FM_KeyRepeat_setFast(int fast);

/* The time to use in place of stock's, in ms: half of it in the menu and in
 * playback, not below the limit above. Elsewhere, and while the switch is off,
 * stock's own. 0 stays 0: stock then uses the interval as the delay. */
int FM_KeyRepeat_delay(uint32_t mode, int stockMs);
int FM_KeyRepeat_interval(uint32_t mode, int stockMs);

#endif
