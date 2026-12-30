#ifndef FM_STOCK_ACTION_H
#define FM_STOCK_ACTION_H

#include "fm_action.h"
#include "fm_menu.h"
#include "fm_stock_settings.h"

struct x70_menu_row;

/* A native operation may require a separate setting buffer, such as RAW
 * development. The provider still serves option metadata from its table. */
struct FM_StockActionNative {
    bool command;
    enum FM_Result (*apply)(const struct x70_menu_row *, uint32_t key);
};
const struct FM_StockActionNative *Focalized_rawMenuAction(const struct x70_menu_row *);
bool FM_StockAction_usesRowOptions(const struct x70_menu_row *);

uint32_t FM_StockAction_liveCurrent(const struct x70_menu_row *row);
bool FM_StockAction_liveChange(const struct x70_menu_row *row, uint32_t key, bool commit);
bool FM_StockAction_liveBusy(const struct x70_menu_row *row);

/* The camera's own settings and commands as actions.
 *
 * A stock action has the id of the menu row that shows it (fm_stock_menu_native.h),
 * so the row and its action are read with one id. Each answer is read from
 * the menu tables when asked.
 *
 * - A setting lists the options its row's table lists, and applying one
 *   commits it as stock's menu does, with every effect stock's menu has.
 * - A row of a mod that still declares through lib/menu is answered from
 *   that declaration.
 *
 * A row whose screen stock draws itself has no action: it is a page
 * (fm_stock_menu_native.h). */

/* Register the provider for the anchor and stock menu numbers. */
void FM_StockAction_boot(void);

/* Whatever covers stock's display (an interface drawing in its place)
 * registers what it does when a command acts on stock's menu underneath. */
struct FM_StockDisplay {
    /* A command closed stock's menu. */
    void (*menuClosed)(void);
    /* A command asks for stock key `key` to be acted on as if pressed (9 is
     * BACK: leave the page). */
    void (*key)(unsigned int key);
    /* A check box answered with the page its row opens instead of changing:
     * open menu row `row`, which is the link to that page from then until
     * it is left (fm_stock_menu_native.h). */
    void (*open)(FM_MenuId row);
};
void FM_StockAction_setDisplay(const struct FM_StockDisplay *display);

/* Written per body. */

/* Stock's menu has committed `key` to `setting` from this row: do whatever
 * else stock's menu does then. `setting` is 0 for a row that is not a stock
 * setting. A body without any does nothing. */
void FM_StockAction_applied(const struct x70_menu_row *row, unsigned int setting,
                            unsigned int key);

/* The row's own table was opened, or one of its options is about to be
 * committed. When the row is itself one option of the setting its page holds
 * (MF ASSIST: FOCUS PEAK HIGHLIGHT), commit that option and return 1. Stock's
 * menu applies it as its cursor reaches the row and keeps it once the table
 * opens, whether or not an option of the table is chosen
 * (ui_menu_update_input_state, event 0x10). */
int FM_StockAction_selectPageOption(const struct x70_menu_row *row);

/* 1 when the row is one option of the setting its page holds, which OK
 * commits with the row's key. */
int FM_StockAction_commitsPageSetting(const struct x70_menu_row *row);

/* The row supplies presentation. Its setting id selects the stock-settings
 * operation. Unknown rows are left with the stock menu or mod action. */
enum FM_SettingId FM_StockAction_setting(const struct x70_menu_row *);
int FM_StockAction_count(const struct x70_menu_row *, enum FM_SettingId);
bool FM_StockAction_option(const struct x70_menu_row *, enum FM_SettingId, int, struct FM_ActionOption *);
uint32_t FM_StockAction_current(const struct x70_menu_row *, enum FM_SettingId);
bool FM_StockAction_change(const struct x70_menu_row *, enum FM_SettingId, uint32_t key, bool commit);
bool FM_StockAction_busy(const struct x70_menu_row *, enum FM_SettingId);

/* The Q menu's artwork resource for `key` of `setting`, or 0 when the body
 * has no Q tile for it. Written per body; the shared provider reads it when
 * a stock choice's own popup record draws no artwork, so every choice list
 * shows the value the Q menu shows. A body without any returns 0. */
unsigned int FM_StockAction_qChoiceArtwork(unsigned int setting, unsigned int key);

#endif
