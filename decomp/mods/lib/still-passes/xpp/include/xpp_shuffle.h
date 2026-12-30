#ifndef XPP_SHUFFLE_H
#define XPP_SHUFFLE_H
/* RANDOM EFFECTS (effects-shuffle/xpp): the look drawn for the current shot (fm_still_drawn.h), read only by the effect
 * passes; nothing is written to their settings, menu rows or recipes. The chain owns xpp_effects_shuffle and
 * effects-shuffle fills it: without that mod, or with RANDOM EFFECTS OFF, active is 0 and the passes use their own
 * settings.
 * The draw is made on the UI task between shots; effects-shuffle latches it for a shot at
 * FM_XppStillRunStarting, before the passes are latched, and clears it at
 * FM_XppStillRunFinished. */
#include "fm_event.h"
#include "../../include/fm_still_drawn.h"

extern struct FM_StillDrawnLook xpp_effects_shuffle;
static inline int xpp_shuffle_active(void) { return xpp_effects_shuffle.active; }
static inline int xpp_shuffle_enabled(void) { return xpp_effects_shuffle.enabled; }

/* The look of the next still is drawn, or NULL: the user's own settings again.
 * An effect prepares what it cannot build inside the shot window. */
struct FM_XppNextLookDrawn { const struct FM_StillDrawnLook *look; };
FM_EVENT(FM_XppNextLookDrawn, FM_EVENT_TASK, "UI task", 0, 0);

#endif
