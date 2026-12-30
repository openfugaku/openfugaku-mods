#ifndef FM_STOCK_SETTINGS_EXR2_FIELDS_H
#define FM_STOCK_SETTINGS_EXR2_FIELDS_H
#include "fm_stock_settings_exr2.h"

struct FM_StockSettingsExr2Field {
    unsigned int field, code_setting;
};

/* Pure target mapping. Dimensioned settings require explicit bank/mode refs;
 * no current record mode or white balance selection is consulted. */
bool FM_StockSettingsExr2_resolveField(struct FM_SettingRef,
    struct FM_StockSettingsExr2Field *);

/* Off-task-safe catalog/code conversion; never applies a setting. */
bool FM_StockSettingsExr2_fieldEncode(struct FM_SettingRef, struct FM_SettingValue,
    struct FM_StockSettingsExr2Field *, int *stored);
bool FM_StockSettingsExr2_fieldDecode(struct FM_SettingRef, int stored, struct FM_SettingValue *);
#endif
