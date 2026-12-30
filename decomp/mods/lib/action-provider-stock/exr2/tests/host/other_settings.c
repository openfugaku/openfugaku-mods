/* Each fixture links one native setting. Any call into another setting
 * needs its own fixture rather than a successful fake. */
#include "fm_stock_action.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_settings_ready.h"
#include "x70_menu_rows.h"

#include <stdlib.h>

void FM_StockSettingsReady_emit(const struct FM_StockSettingsReady *ready) { (void)ready; }

static void changed(void) {}
static void schedule(unsigned int delay_ms) {}

__attribute__((weak)) const struct FM_StockSettingsExr2PreviewPort FM_StockAction_livePort = {
    .changed = changed, .schedule = schedule,
};

__attribute__((weak)) unsigned int x70_menu_node_option_count(const struct x70_menu_node *node)
{
    abort();
}

__attribute__((weak)) int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{
    abort();
}

__attribute__((weak)) int FM_StockAction_fnOption(const struct x70_menu_row *row, int index,
    struct FM_ActionOption *out)
{
    abort();
}

__attribute__((weak)) unsigned int FM_StockSettingsExr2_fnCurrent(unsigned int setting, unsigned int button)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_fnApply(unsigned int setting, unsigned int button, uint32_t key)
{
    abort();
}

__attribute__((weak)) uint32_t FM_StockSettingsExr2_lcdCurrent(unsigned int setting)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_lcdPreview(unsigned int setting, uint32_t key)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_lcdApply(unsigned int setting, uint32_t key)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_qualityPreview(unsigned int setting, uint32_t key)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_qualityApply(unsigned int setting, uint32_t key)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_livePreview(const struct FM_StockSettingsExr2Picker *picker,
    const struct FM_StockSettingsExr2PreviewPort *port, uint32_t key)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_liveApply(const struct FM_StockSettingsExr2Picker *picker,
    const struct FM_StockSettingsExr2PreviewPort *port, uint32_t key)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_liveBusy(const struct FM_StockSettingsExr2Picker *picker)
{
    abort();
}

__attribute__((weak)) bool FM_StockSettingsExr2_liveReady(unsigned int setting)
{
    return true;
}

/* Stock routines the provider's other settings call. */
__attribute__((weak)) void ui_apply_setting(unsigned int setting, unsigned int key)
{
    abort();
}

__attribute__((weak)) unsigned int ui_setting_current_value(unsigned int setting)
{
    abort();
}

__attribute__((weak)) int ui_setting_get_current_profile_value(int setting, int image)
{
    abort();
}

__attribute__((weak)) void ui_setting_set_current_profile_value(int setting, int value, int image)
{
    abort();
}

__attribute__((weak)) void ui_setting_set_current_profile_value_forward(int setting, int value, int image)
{
    abort();
}

__attribute__((weak)) int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{
    abort();
}
