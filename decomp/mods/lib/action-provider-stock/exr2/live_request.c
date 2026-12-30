/* A live change as stock's open menu makes it, from a mod's own menu. */
#include "live_port.h"
#include "fm_critical_sections.h"
#include "x70_menu_types.h"
#include "api.h"

/* A request from a menu ends with stock drawing the menu its cursor is in
 * (ui_handle_menu_execution_event, 0x01070620, picks the scene by the cursor's
 * root), and the cursor keeps its last place after the menu has closed. After
 * SET-UP that put stock's SET-UP scene over the shooting display with no menu
 * open, and Focal's close waited for the shooting scene until its limit
 * (-215). A closed menu's cursor goes back to its power-on state; opening a
 * menu sets it again. Stock opens its menu on the UI task and a preview
 * resumes on the timer task, on the same core. */
void FM_StockAction_forgetClosedMenu(void)
{
    volatile struct x70_menu_cursor *cursor = &menu_cursor;
    const FM_CriticalToken token = FM_Critical_localEnter();
    if (!cursor->active_1368) {
        cursor->node_0 = 0;
        cursor->value_4 = 0;
    }
    FM_Critical_localLeave(token);
}

bool FM_StockAction_liveRequest(unsigned int setting, uint32_t key)
{
    FM_StockAction_forgetClosedMenu();
    ui_request_execution_1e_with_value((int)setting, (int)key,
                                       FM_STOCK_ACTION_LIVE_APPLY_ORIGIN);
    return ui_record_avout_dispatch_candidate() != 0;
}
