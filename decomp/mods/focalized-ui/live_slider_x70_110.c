/* X70 1.10 stock adapters for the brightness and color feature. */
#include "live_slider.h"
#include "fm_stock_menu_native.h"
#include "menu_model.h"
#include "rows_x70_110.h"
#include "direct_actions.h"
#include "resources.h"
#include "api.h"
#include "x70_menu.h"

static int read_value(const struct Focalized_MenuItem *item)
{
    return (int)ui_setting_get_current_profile_value_forward(item->declaration->settings[0], 0);
}

static int step(const struct Focalized_MenuItem *item, int level)
{
    return Focalized_directSliderStep(item->declaration->settings[0], (unsigned int)level);
}

static int finish(const struct Focalized_MenuItem *item, int level)
{
    return Focalized_directSliderFinish(item->declaration->settings[0], (unsigned int)level);
}

const struct Focalized_LiveSlider Focalized_brightnessSlider_x70_110 = {
    .title_resource = FOCALIZED_RESOURCE_LCD_BRIGHTNESS_TITLE,
    .hints_resource = FOCALIZED_RESOURCE_LCD_SLIDER_HINTS,
    .minimum = 0, .maximum = 10, .center = 5, .read = read_value,
    .step = step, .finish = finish,
};
const struct Focalized_LiveSlider Focalized_colorSlider_x70_110 = {
    .title_resource = FOCALIZED_RESOURCE_LCD_COLOR_TITLE,
    .hints_resource = FOCALIZED_RESOURCE_LCD_SLIDER_HINTS,
    .minimum = 0, .maximum = 10, .center = 5, .read = read_value,
    .step = step, .finish = finish,
};

const struct Focalized_LiveSlider *Focalized_menuSlider(uint32_t row)
{
    const struct x70_menu_node *parent = 0;
    const struct Focalized_RowDeclaration *declaration;
    unsigned int raw;
    if (!FM_StockMenu_nativeRow(row, &parent, &raw) || !parent || !parent->children_18) return 0;
    declaration = Focalized_RowDeclaration_x70_110(parent, parent->children_18[raw].node,
                                                   (int)parent->children_18[raw].key);
    return declaration ? declaration->slider : 0;
}
