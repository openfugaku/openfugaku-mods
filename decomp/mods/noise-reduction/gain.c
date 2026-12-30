/* HIGH ISO NR BELOW -4, on engines that take a gain for the level: -5, -6 and
 * -7 continue stock's scale. */
#include "fm_features.h"
#include "fm_noise_floor.h"
#if FM_NOISE_FLOOR_GAIN
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_json.h"
#include "fm_menu_declare.h"
#include "fm_still_noise.h"
#include "fm_still_quality.h"

volatile int FM_NoiseReduction_extension = FM_NR_BELOW_MINUS_FOUR;

static void gain(const struct FM_StillNoiseGain *request)
{
    if (!FM_FEATURE_HIDDEN())
        *request->gain = FM_StillQuality_noiseGain(__atomic_load_n(&FM_NoiseReduction_extension, __ATOMIC_RELAXED));
}
FM_ON(FM_StillNoiseGain, gain);

static const struct FM_ActionChoiceDeclaration choices[] = {
    {"OFF", 0, 0, "off"},
    {"-5", 1, 0, "-5"},
    {"-6", 2, 0, "-6"},
    {"-7", 3, 0, "-7"},
};
FM_CHOICE_SETTING(setting, "high_iso_nr_extension", FM_NoiseReduction_extension, choices);
FM_ACTION(high_iso_nr_extension, .label = "HIGH ISO NR BELOW -4",
          .value = &FM_NoiseReduction_extension, FM_CHOICES(choices), .settings = &setting);
FM_MENU(high_iso_nr_extension, VALUE(high_iso_nr_extension));
FM_MENU_ATTACH(high_iso_nr_extension, OPTIONAL(IN(fujimod_page)), ORDER(21));
#endif
