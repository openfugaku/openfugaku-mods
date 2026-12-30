#include "../../include/fm_stock_rule_lift.h"
#include "api.h"
#include "fm_event.h"
#include "x70mod.h"

FM_EVENT_DEFINE(FM_StockRuleLift);

bool FM_StockSettings_liftsRule(enum FM_SettingId setting, enum FM_SettingStockRule rule)
{
    return setting == FM_Setting_DigitalFocalLength && rule == FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY;
}

/* The stock resolver's inputs are mode, RAW-disabled, drive and zoom.
 * Resolve its existing rows with the JPEG value for RAW-disabled. This
 * removes only the RAW exclusion; the mode/drive restrictions still apply.
 * Caller-owned settings and the RAW format selection are never modified. */
int teleconverter_resolve_compatibility(const int *values, unsigned int count,
    const int *keys, const int *table, unsigned int rows, unsigned int columns,
    unsigned int column, int *weights, unsigned int weight_count)
{
    int adjusted[X70MOD_RAW_TELECONVERTER_COMPATIBILITY_COUNT];
    unsigned int index;
    bool lifted = false;
    FM_StockRuleLift_emit(&(struct FM_StockRuleLift){
        FM_Setting_DigitalFocalLength, FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY, &lifted});
    if (!lifted)
        return ui_setting_lookup_compatible_row(values, count, keys, table, rows,
                                                 columns, column, weights, weight_count);
    for (index = 0; index < X70MOD_RAW_TELECONVERTER_COMPATIBILITY_COUNT; ++index)
        adjusted[index] = values[index];
    adjusted[X70MOD_RAW_TELECONVERTER_COMPATIBILITY_RAW_INDEX] = uicom_raw_option_is_disabled(0);
    return ui_setting_lookup_compatible_row(adjusted, count, keys, table, rows,
                                             columns, column, weights, weight_count);
}
FM_HOOK_CALL(ui_table_resolve_super_resolution_zoom_d8, ui_setting_lookup_compatible_row,
              1, teleconverter_resolve_compatibility);
