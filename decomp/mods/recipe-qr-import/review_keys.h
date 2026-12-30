#ifndef FM_RECIPE_QR_REVIEW_KEYS_H
#define FM_RECIPE_QR_REVIEW_KEYS_H

#include "../focalized-ui/input_profile.h"
#include "fm_focal_host.h"
#include "focal_ui.h"

struct FM_RecipeQrKeys {
    unsigned int key, next_ms;
};

/* Review sits over REC, where UI_REPEAT_PREVIEW can send a repeat every
 * 100 ms. Limit vertical moves to the X70 600/200 ms navigation cadence
 * (ui_configure_input_repeat_profile, profile 1). Leave delivery, focus
 * and release ownership to Focal and keep stock's other keys untouched. */
static inline int FM_RecipeQr_filterRepeat(struct FM_RecipeQrKeys *keys,
                                         unsigned int key, unsigned int phase)
{
    struct Focal_Event event;
    if (Focalized_inputIsRelease(phase)) {
        if (keys->key == key) keys->key = 0;
        return 0;
    }
    if (!Focalized_inputEvent(key, phase, &event) || event.kind != FOCAL_MOVE ||
        (event.direction != FOCAL_UP && event.direction != FOCAL_DOWN)) return 0;

    unsigned int now = FM_FocalHost_timestampMs();
    if (Focalized_inputIsPress(phase)) {
        keys->key = key;
        keys->next_ms = now + 600;
    } else {
        if (keys->key != key || (int)(now - keys->next_ms) < 0) return 1;
        keys->next_ms = now + 200;
    }
    return 0;
}

#endif
