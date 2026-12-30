#ifndef FM_STOCK_SETTINGS_EXR2_RECORD_MODE_H
#define FM_STOCK_SETTINGS_EXR2_RECORD_MODE_H

#include "api.h"

/* Prepares the record mode the current settings select, as stock does after
 * writing the DRIVE profile value. */
static inline void FM_StockSettingsExr2_prepareRecordMode(void)
{
    int command = ui_select_record_action_with_setting_override();
    ui_prepare_record_mode_settings(ui_record_mode_from_command((unsigned int)command));
}

#endif
