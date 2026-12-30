#include "target/fm_still_compile.h"
#include "include/fm_still_effects.h"

FM_EVENT_DEFINE(FM_StillEffectsAsked);

bool FM_StillEffectsOf(const FM_StillShot *shot, struct FM_StillEffects *effects)
{
    bool answered = false;
    if (shot->origin == FM_STILL_RAW_CONVERSION)
        FM_StillEffectsAsked_emit(&(struct FM_StillEffectsAsked){shot, effects, &answered});
    return answered;
}
