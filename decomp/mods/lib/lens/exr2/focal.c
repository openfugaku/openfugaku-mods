/* EXR II lens provider (X-E2 4.11, X-E2S 1.11).
 *
 * The lens task tells stock each zoom step it reads from the lens through
 * configuration_set_lookup_selection (X-E2S 0x009ed1bc, called from
 * 0x00a16d10), which keeps it in configuration_lookup_cache + 0xc: the
 * target field lens_zoom_step_address. configuration_channel_primary_tenths
 * (X-E2S 0x009f4838) reads that step's entry of the attached lens's
 * 35 mm-equivalent table (per-lens data 0x3e21fd + 2 * step, 0.1 mm) and
 * returns hundredths of a millimeter, zero past the lens's step count or
 * without lens data. A captured XF23mmF1.4 R carries 230 in its optical table
 * (0x3e2134) and 350 in this one. */
#include "../include/fm_lens_provider.h"
#include "gen/lens_exr2_target.generated.h"

extern int configuration_channel_primary_tenths(int step);
extern int ui_setting_get_current_profile_value_forward(int setting, int image);

/* MOUNT ADAPTOR SETTING: UI_SETP_MNT_ADPT chooses LENS 1..6. LENS 1..4 have
 * fixed focal lengths; LENS 5 and 6 are set by the user
 * (UI_SETP_MNT_ADPT_FOCAL_LENGTH_LENS5/6, whole millimeters). */
#define MOUNT_ADAPTOR 0x5e
#define MOUNT_ADAPTOR_FOCAL_LENS5 0x68
#define MOUNT_ADAPTOR_FOCAL_LENS6 0x69
static const unsigned char fixed_adaptor_focal[] = {21, 24, 28, 35};

/* An adapted lens's true focal length on this APS-C sensor, as an
 * equivalent: 1.5 times. */
static uint32_t adaptor_equivalent(void)
{
    int lens = ui_setting_get_current_profile_value_forward(MOUNT_ADAPTOR, 0), focal;
    if (lens >= 0 && lens < (int)sizeof fixed_adaptor_focal)
        focal = fixed_adaptor_focal[lens];
    else if (lens == 4)
        focal = ui_setting_get_current_profile_value_forward(MOUNT_ADAPTOR_FOCAL_LENS5, 0);
    else if (lens == 5)
        focal = ui_setting_get_current_profile_value_forward(MOUNT_ADAPTOR_FOCAL_LENS6, 0);
    else
        return 0;
    return focal > 0 && focal < 10000 ? (uint32_t)focal * 150u : 0;
}

uint32_t FM_LensProvider_equivalentFocalLength(void)
{
    int step = *(volatile const int *)LENS_EXR2_LENS_ZOOM_STEP_ADDRESS;
    int focal = configuration_channel_primary_tenths(step);
    return focal > 0 ? (uint32_t)focal : adaptor_equivalent();
}
