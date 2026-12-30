#include "fm_event.h"
#include "fm_features.h"
#include "../include/fm_mod_declarations.h"
#include "fm_raw_photometry_choice.h"
#include "x70_metering.h"

/* X-Processor 4 bodies list no row for it: RAW HIGHLIGHT is always offered there. */
#ifndef XP4_TARGET
FM_FEATURE("RAW HIGHLIGHT");
#endif

#define RAW_HIGHLIGHT_MARGIN_CEV 33

int raw_highlight_calculate(const struct metering_sample *sample, struct metering_result *result)
{
    int peak = -32768;
    int clip_offset = FM_PhotometryChoices_rawClipOffset();
    unsigned int i;
    if ((sample->mode & METERING_JOB_FLAGS) != METERING_RAW_HIGHLIGHT_JOB_FLAG) return 0;
    for (i = 0; i < METERING_GRID_CELLS; ++i)
        if (sample->luma[i] > peak) peak = sample->luma[i];
    result->value = peak - clip_offset + RAW_HIGHLIGHT_MARGIN_CEV;
    result->detail[0] = peak;
    result->detail[1] = clip_offset;
    result->detail[2] = RAW_HIGHLIGHT_MARGIN_CEV;
    result->detail[3] = sample->baseline;
    result->detail[4] = sample->stock;
    return 1;
}
static int raw_highlight_active(unsigned int mode)
{
    return (mode&METERING_JOB_FLAGS)==METERING_RAW_HIGHLIGHT_JOB_FLAG;
}
static const struct metering_policy raw_highlight_policy = {
    .priority = 100,
    .active = raw_highlight_active,
    .replace = raw_highlight_calculate,
    .selection_flags = 0,
};
/* lib/metering calls the policy on the calculation task, on core 1. */
FM_CORE1_CODE(raw_highlight_active);
FM_CORE1_CODE(raw_highlight_calculate);

static void raw_highlight_offer(void) { FM_PhotometryChoices_offerRawHighlight(!FM_FEATURE_HIDDEN()); }
FM_ON(FM_FeaturesChanged, raw_highlight_offer);

static void raw_highlight_register(void)
{
    metering_register_policy(&raw_highlight_policy);
    raw_highlight_offer();
}
FM_ON(FM_BootSettings, raw_highlight_register);
