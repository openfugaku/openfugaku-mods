#include "fm_features.h"
#include "fm_raw_zoom.h"
#include "fm_stock_rule_lift.h"

FM_FEATURE("RAW TELECONVERTER");

/* Stock turns DIGITAL TELE-CONV. off with RAW and RAW+JPEG. The feature keeps
 * it, where the body's part can lift that rule. */
static bool enabled(void)
{
    return !FM_FEATURE_HIDDEN() &&
           FM_StockSettings_liftsRule(FM_Setting_DigitalFocalLength, FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY);
}

static void allow_with_raw(const struct FM_StockRuleLift *stock)
{
    if (stock->setting == FM_Setting_DigitalFocalLength &&
        stock->rule == FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY && enabled())
        *stock->lifted = true;
}
FM_ON(FM_StockRuleLift, allow_with_raw);

static void carry_zoom(const struct FM_RawZoomQuery *raw)
{
    if (enabled())
        *raw->carried = true;
}
FM_ON(FM_RawZoomQuery, carry_zoom);
