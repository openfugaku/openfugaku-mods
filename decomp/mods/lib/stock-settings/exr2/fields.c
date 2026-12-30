#include "fm_stock_settings_exr2_fields.h"
#include "fm_stock_action_facts.h"

bool FM_StockSettingsExr2_resolveField(struct FM_SettingRef ref,
    struct FM_StockSettingsExr2Field *out)
{
    struct FM_StockSettingsExr2Field result = {0};
    if (!out || ref.session) return false;
#if FM_STOCK_WB_COUNT
    static const unsigned short red[] = FM_STOCK_WB_SHIFT_R_FIELDS;
    static const unsigned short blue[] = FM_STOCK_WB_SHIFT_B_FIELDS;
    static const unsigned short iso[] = {FM_STOCK_SETTING_ISO_PSAM,
        FM_STOCK_SETTING_ISO_MULTI_EXPO, FM_STOCK_SETTING_ISO_PANORAMA};
    static const unsigned short dr[] = {FM_STOCK_SETTING_DRANGE, FM_STOCK_SETTING_DRANGE_MULTI_EXPO};
    static const unsigned short automatic[3][3][3] = {FM_STOCK_ISOAUTO_BASE_FIELDS,
        FM_STOCK_ISOAUTO_MAX_FIELDS, FM_STOCK_ISOAUTO_LOWSPD_SHUT_FIELDS};
    if (ref.instance == FM_SETTING_WHITE_BALANCE_MODE && ref.target >= 1 && ref.target <= 11) {
        if (ref.setting->id == FM_Setting_WhiteBalanceRed) {
            result.field = red[ref.target - 1]; result.code_setting = FM_STOCK_SETTING_WB_TUNING_R;
        } else if (ref.setting->id == FM_Setting_WhiteBalanceBlue) {
            result.field = blue[ref.target - 1]; result.code_setting = FM_STOCK_SETTING_WB_TUNING_B;
        }
    } else if (ref.instance == FM_SETTING_RECORD_MODE_BANK && ref.target >= 1 && ref.target <= 3) {
        if (ref.setting->id == FM_Setting_Iso) result.field = iso[ref.target - 1];
        else if (ref.setting->id == FM_Setting_DynamicRange && ref.target <= 2) result.field = dr[ref.target - 1];
    } else if (ref.instance == FM_SETTING_ISO_AUTO_RECORD_BANK && ref.target >= 1 && ref.target <= 9) {
        int axis = ref.setting->id == FM_Setting_IsoAutoBase ? 0 : ref.setting->id == FM_Setting_IsoAutoMaximum ? 1 :
            ref.setting->id == FM_Setting_IsoAutoMinimumShutter ? 2 : -1;
        if (axis >= 0) result.field = automatic[axis][(ref.target - 1) / 3][(ref.target - 1) % 3];
    } else if (ref.instance == FM_SETTING_LIVE && !ref.target) {
        switch (ref.setting->id) {
        case FM_Setting_WhiteBalance: result.field = FM_STOCK_SETTING_WB; break;
        case FM_Setting_WhiteBalanceTemperature: result.field = FM_STOCK_SETTING_WB_KELVIN; break;
        case FM_Setting_Sharpness: result.field = FM_STOCK_SETTING_SHARPNESS; break;
        case FM_Setting_NoiseReduction: result.field = FM_STOCK_SETTING_NR; break;
        case FM_Setting_HighlightTone: result.field = FM_STOCK_SETTING_HIGHLIGHT; break;
        case FM_Setting_ShadowTone: result.field = FM_STOCK_SETTING_SHADOW; break;
        case FM_Setting_Color: result.field = FM_STOCK_SETTING_STILLCOLOR; break;
        default: break;
        }
    }
#else
    (void)ref;
#endif
    if (!result.field) return false;
    if (!result.code_setting) result.code_setting = result.field;
    *out = result;
    return true;
}


extern int uicom_map_setting_code(unsigned int setting, int value, int from, int to);
enum { STOCK_CODE_UNAVAILABLE = INT32_MAX - 1 };

bool FM_StockSettingsExr2_fieldEncode(struct FM_SettingRef ref, struct FM_SettingValue value,
    struct FM_StockSettingsExr2Field *out, int *stored)
{
    struct FM_StockSettingsExr2Field field;
    uint32_t key;
    if (!out || !stored || !FM_StockSettingsExr2_resolveField(ref, &field) ||
        !FM_StockSettingsExr2_catalogKey(ref.setting->id, value, &key)) return false;
    int code = uicom_map_setting_code(field.code_setting, (int)key, 0, 1);
    if (code < 0 || code == STOCK_CODE_UNAVAILABLE ||
        uicom_map_setting_code(field.code_setting, code, 1, 0) != (int)key) return false;
    *out = field;
    *stored = code;
    return true;
}

bool FM_StockSettingsExr2_fieldDecode(struct FM_SettingRef ref, int stored, struct FM_SettingValue *out)
{
    struct FM_StockSettingsExr2Field field;
    if (!out || stored < 0 || stored == STOCK_CODE_UNAVAILABLE ||
        !FM_StockSettingsExr2_resolveField(ref, &field)) return false;
    int key = uicom_map_setting_code(field.code_setting, stored, 1, 0);
    if (key < 0 || key == STOCK_CODE_UNAVAILABLE ||
        uicom_map_setting_code(field.code_setting, key, 0, 1) != stored) return false;
    return FM_StockSettingsExr2_catalogValue(ref.setting->id, (uint32_t)key, out);
}
