#include "x70mod.h"
#include "fm_stock_settings_exr2.h"
#include "fm_event.h"
#include "../include/fm_setting_applied.h"
#include "ui/core/ui_core_frame_state.h"

extern int menu_cursor_dispatch_event(int event, int argument, int kind, int extra);
extern int stock_menu_cursor_dispatch_and_refresh(int event, int argument, int kind, int extra);

static void applied(const struct FM_SettingApplied *event)
{
    FM_StockSettingsExr2_driveApplied(event->setting);
}
FM_ON(FM_SettingApplied, applied);

/* menu_cursor_dispatch_event event 2 closes a stock menu: kinds 0x1d and
 * 0x1f accept, 0x1c and 0x1e cancel; the closing node's id is its setting.
 * Accepting the DRIVE menu's unchanged choice applies no setting, so it is
 * reported here (X-E2S kit 90c: STILL IMAGE in the DRIVE button's menu left
 * FOCUS BKT on). */
int FM_StockSettingsExr2_dispatchMenu(int event, int argument, int kind, int extra)
{
    const struct tree_node *node = menu_cursor.node_0;
    const unsigned int setting = node ? (unsigned int)node->id_8 : 0;
    const int result = menu_cursor_dispatch_event(event, argument, kind, extra);
    if (event == 2 && (kind == 0x1d || kind == 0x1f))
        FM_StockSettingsExr2_driveApplied(setting);
    return result;
}
/* When Focal supplies its own refresh routine, this selector still names the
 * call inside the original firmware. The Focal routine uses the same
 * dispatcher to report stock DRIVE choices on recovery outputs. */
FM_HOOK_CALL(stock_menu_cursor_dispatch_and_refresh, menu_cursor_dispatch_event, 1,
              FM_StockSettingsExr2_dispatchMenu);
