/* The RAW editor's FILM EFFECTS request (xpp_still_conversion.h): RAM only, set by the UI task between
 * conversions and read by the effect passes on the developer's task. */
#include "../../still-passes/xpp/include/xpp_still_conversion.h"
#include "fm_raw_effects.h"
#include "fm_xpp_still_events.h"

#pragma GCC target("general-regs-only")

FM_NOTICE_EVENT_DEFINE(FM_RawEffectsRequestChanged);

enum { PLAY = 4 };
extern const volatile unsigned char ui_mode;

static struct FM_RawEffects request;
static unsigned int requested;

void FM_Xt20Raw_setEffects(const struct FM_RawEffects *effects)
{
    __atomic_store_n(&requested, 0u, __ATOMIC_SEQ_CST);
    if (effects) {
        request = *effects;
        __atomic_store_n(&requested, 1u, __ATOMIC_RELEASE);
    }
    FM_RawEffectsRequestChanged_emit();
}

const struct FM_RawEffects *FM_Xt20Raw_effects(void)
{
    return ui_mode == PLAY && __atomic_load_n(&requested, __ATOMIC_ACQUIRE) ? &request : 0;
}
