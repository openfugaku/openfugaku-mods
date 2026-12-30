#include <stdint.h>
#include "../../include/fm_stock_framing_guide.h"
#include "api.h"
#include "shape_stock_ids.generated.h"

/* The profile keys: 0 GRID 9, 1 HD FRAMING, 3 GRID 24; key 2 has no row. */
static const unsigned int keys[] = {
    [FM_GUIDE_GRID_9] = 0, [FM_GUIDE_HD_FRAMING] = 1, [FM_GUIDE_GRID_24] = 3,
};

enum FM_FramingGuide FM_StockFramingGuide_saved(void)
{
    const unsigned int key = ui_setting_current_value(SHAPE_NATIVE_GUIDELINE_SETTING);
    return key == keys[FM_GUIDE_GRID_24] ? FM_GUIDE_GRID_24 :
        key == keys[FM_GUIDE_HD_FRAMING] ? FM_GUIDE_HD_FRAMING : FM_GUIDE_GRID_9;
}

void FM_StockFramingGuide_restore(enum FM_FramingGuide guide)
{
    ui_apply_setting(SHAPE_NATIVE_GUIDELINE_SETTING, keys[guide]);
}

/* UI_SETP_LCD_CUSTOM_GUIDE holds 0 for a checked box. */
bool FM_StockFramingGuide_shown(void)
{
    return !ui_setting_get_current_profile_value_forward(SHAPE_NATIVE_GUIDELINE_DISPLAY_SETTING, 0);
}

void FM_StockFramingGuide_show(bool shown)
{
    ui_setting_set_current_profile_value_forward(SHAPE_NATIVE_GUIDELINE_DISPLAY_SETTING, shown ? 0 : 1, 0);
}
