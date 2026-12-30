/* ISO AUTO SETTING > MIN. SHUTTER SPEED: AUTO, after the X-T3 5.11 (NOTES.md):
 * the slowest speed follows the lens's focal length. */
#include "fm_event.h"
#include "fm_exposure_min_shutter.h"
#include "fm_features.h"
#include "min_shutter.h"

FM_FEATURE("MIN. SHUTTER SPEED AUTO");

static void offer(void) { FM_Exposure_minShutterAutoOffer(!FM_FEATURE_HIDDEN()); }
FM_ON(FM_FeaturesChanged, offer);

static void start(void)
{
    FM_Exposure_minShutterAuto(FM_minShutterAutoTv100);
    offer();
}
FM_ON(FM_BootScreenOn, start);
