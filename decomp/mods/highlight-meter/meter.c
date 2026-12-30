#include "fm_event.h"
#include "fm_features.h"
#include "../include/fm_mod_declarations.h"
#include "fm_photometry_choices.h"
#include "x70_metering.h"
#include "gr_policy.h"

FM_FEATURE("HIGHLIGHT METERING");

static const struct metering_policy highlight_policy={
    .priority=0,
    .active=highlight_gr_policy_active,
    .replace=highlight_gr_policy_replace,
    .selection_flags=FM_PhotometryChoices_jobFlags,
};
/* lib/metering calls the policy on the calculation task, on core 1. */
FM_CORE1_CODE(highlight_gr_policy_active);
FM_CORE1_CODE(highlight_gr_policy_replace);

static void highlight_meter_offer(void) { FM_PhotometryChoices_offerHighlight(!FM_FEATURE_HIDDEN()); }
FM_ON(FM_FeaturesChanged, highlight_meter_offer);

FM_ON(FM_BootSettings, highlight_meter_offer);

static void highlight_meter_register(void) { metering_register_policy(&highlight_policy); }
FM_ON(FM_BootScreenOn, highlight_meter_register);
