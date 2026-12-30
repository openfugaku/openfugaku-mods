/* tone-steps on the X-T3 5.11: C1-C7 carry the extra keys (lib/custom-setting-extras). 0 means no
 * extra row; recall restores the stock value first and then this one, so a slot whose value is not
 * the one the half step stands on ends with no extra. */
#include "fm_custom_extra.h"
#include "../tone_steps_xp4.h"

static int highlight_extra_get(void) { return tone_steps_xp4_extra_get(0); }
static int shadow_extra_get(void) { return tone_steps_xp4_extra_get(1); }
static void highlight_extra_set(int value) { tone_steps_xp4_extra_set(0, value); }
static void shadow_extra_set(int value) { tone_steps_xp4_extra_set(1, value); }
static const struct FM_CustomExtra highlight_extra = {"highlight_tone_extra", 0, highlight_extra_get, highlight_extra_set,
                                                     TONE_STEPS_XP4_HIGHLIGHT};
static const struct FM_CustomExtra shadow_extra = {"shadow_tone_extra", 0, shadow_extra_get, shadow_extra_set,
                                                  TONE_STEPS_XP4_SHADOW};
FM_CUSTOM_EXTRA_ENROLL(highlight_extra);
FM_CUSTOM_EXTRA_ENROLL(shadow_extra);
