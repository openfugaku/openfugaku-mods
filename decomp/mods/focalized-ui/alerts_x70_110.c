/* After boot, a conversion setting that is on reminds the user with its
 * stock indicator artwork: DIGITAL TELE-CONV. at the focal length in use,
 * and WIDE CONVERSION LENS. A change to the setting takes its alert away. */
#include "fm_event.h"
#include "fm_setting_applied.h"
#include "focal_banners.h"
#include "alerts.h"
#include "api.h"
#include "target_facts.generated.h"
#include "ui/record/ui_input_settings.h"

#define TELE_TOPIC "tele-converter"
#define WIDE_TOPIC "wide-conversion-lens"

/* Stock maps a profile code to the setting's UI step (uicom_setting_service). */
int uicom_map_setting_code(unsigned int setting, int value, int from, int to);

static int wide_lens(void)
{
    return ui_input_settings.lens_conv_setting == FOCALIZED_LENS_CONVERSION_WIDE;
}

static int teleconverter_step(void)
{
    return uicom_map_setting_code(FOCALIZED_TELECONVERTER_SETTING,
        ui_setting_get_current_profile_value_forward(FOCALIZED_TELECONVERTER_SETTING, 0), 1, 3);
}

/* The framed focal length stock draws for the teleconverter's step. */
static unsigned int focal_length_artwork(int step, int wide)
{
    if (step == FOCALIZED_TELECONVERTER_35_STEP)
        return wide ? FOCALIZED_TELECONVERTER_26_ART : FOCALIZED_TELECONVERTER_35_ART;
    if (step == FOCALIZED_TELECONVERTER_50_STEP)
        return wide ? FOCALIZED_TELECONVERTER_38_ART : FOCALIZED_TELECONVERTER_50_ART;
    return 0;
}

/* Every overlay is loaded, so stock's indicator artwork resolves. */
static void raise_boot_alerts(void)
{
    const unsigned int artwork = focal_length_artwork(teleconverter_step(), wide_lens());
    if (artwork) Focalized_alertRaise(TELE_TOPIC, artwork);
    if (wide_lens()) Focalized_alertRaise(WIDE_TOPIC, FOCALIZED_LENS_CONVERSION_ART);
}
FM_ON(FM_BootBackground, raise_boot_alerts);

static void setting_applied(const struct FM_SettingApplied *event)
{
    if (event->setting == FOCALIZED_TELECONVERTER_SETTING) Focal_bannerDismiss(TELE_TOPIC);
    else if (event->setting == FOCALIZED_LENS_CONVERSION_SETTING) Focal_bannerDismiss(WIDE_TOPIC);
}
FM_ON(FM_SettingApplied, setting_applied);
