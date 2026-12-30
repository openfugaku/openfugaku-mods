#ifndef FM_STILL_EFFECTS_H
#define FM_STILL_EFFECTS_H

#include <stdbool.h>
#include "fm_event.h"
#include "fm_still_passes.h"

/* The film effects a RAW development asks for, in the effects' own setting
 * values. An effect it covers takes them for that picture in place of the
 * user's settings, which are never written. */
struct FM_StillEffects {
    unsigned char halation, halation_color, halation_size;
    unsigned char mist, mist_type;
    unsigned char leaks, leaks_color, leaks_expired;
    unsigned int leak_seed;     /* nonzero: the same leak in the preview and the saved JPEG */
};

/* In an effect's latch: whether this picture's development asks for its own
 * effects, and which. The user's settings hold otherwise. */
bool FM_StillEffectsOf(const FM_StillShot *shot, struct FM_StillEffects *effects);

struct FM_StillEffectsAsked { const FM_StillShot *shot; struct FM_StillEffects *effects; bool *answered; };
FM_EVENT(FM_StillEffectsAsked, FM_EVENT_TASK, "still pass latch", 0, 0);

#endif
