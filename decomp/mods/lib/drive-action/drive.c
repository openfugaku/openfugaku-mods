/* Stock DRIVE as the action "drive": Q, Fn and extensions read and apply it
 * through the body's stock settings. */
#include "fm_actions_stock.h"
#include "fm_stock_settings.h"
#include "fm_event.h"

enum { STOCK_DRIVE_DECLARATION = 0xf000 };

static const struct FM_StockActionBinding drive = {
    STOCK_DRIVE_DECLARATION, {FM_SETTING(Drive), FM_SETTING_LIVE, 0, 0}, "drive", "DRIVE",
    FM_ACTION_DESTINATION_Q | FM_ACTION_DESTINATION_FN, FM_ACTION_CHOICE,
};

static void attach(void)
{
    (void)FM_ActionsAttachStock(FM_StockSettingsBody(), &drive, 1);
}
FM_ON(FM_BootScreenOn, attach);
