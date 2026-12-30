#ifndef FM_CUSTOM_SETTINGS_BKT_DRIVE_ACTIVATION_H
#define FM_CUSTOM_SETTINGS_BKT_DRIVE_ACTIVATION_H

#include "fm_stock_settings.h"

/* EXR II settles synchronously. A failed DRIVE readback still has a token. */
static bool commit_bracket(void)
{
    return FM_StockSettingsCommitName(FM_StockSettingsBody(), FM_SETTING(FilmSimulationBracket),
        "on") == FM_SETTING_SYNC_COMMITTED;
}

#endif
