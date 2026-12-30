#include <assert.h>
#include "fm_stock_settings_exr2_fields.h"
#define FIXTURE_SETTING(name) FM_STOCK_SETTING_DEFINE(name, 0)
FM_STOCK_SETTINGS(FIXTURE_SETTING)
#undef FIXTURE_SETTING
static unsigned int field(const struct FM_StockSetting *id, enum FM_SettingInstance instance, unsigned int target)
{
    struct FM_StockSettingsExr2Field result = {999,999};
    bool ok = FM_StockSettingsExr2_resolveField((struct FM_SettingRef){id,instance,target,0}, &result);
    if (!ok) assert(result.field == 999 && result.code_setting == 999);
    return ok ? result.field : 0;
}
int main(void)
{
    for (unsigned int bank = 1; bank <= 3; ++bank) {
        assert(field(FM_SETTING(Iso),FM_SETTING_RECORD_MODE_BANK,bank) == 119 + bank);
        for (unsigned int profile = 1; profile <= 3; ++profile) {
            unsigned int target = (bank - 1) * 3 + profile;
            assert(field(FM_SETTING(IsoAutoBase),FM_SETTING_ISO_AUTO_RECORD_BANK,target) == 199 + target);
            assert(field(FM_SETTING(IsoAutoMaximum),FM_SETTING_ISO_AUTO_RECORD_BANK,target) == 208 + target);
            assert(field(FM_SETTING(IsoAutoMinimumShutter),FM_SETTING_ISO_AUTO_RECORD_BANK,target) == 217 + target);
        }
    }
    for (unsigned int mode = 1; mode <= 11; ++mode) {
        assert(field(FM_SETTING(WhiteBalanceRed),FM_SETTING_WHITE_BALANCE_MODE,mode) ==
            (mode == 10 ? 0 : mode == 11 ? 119 : 109 + mode));
        assert(field(FM_SETTING(WhiteBalanceBlue),FM_SETTING_WHITE_BALANCE_MODE,mode) ==
            (mode == 10 ? 0 : mode == 11 ? 139 : 129 + mode));
    }
    assert(field(FM_SETTING(DynamicRange),FM_SETTING_RECORD_MODE_BANK,1) == 100);
    assert(field(FM_SETTING(DynamicRange),FM_SETTING_RECORD_MODE_BANK,2) == 101);
    assert(!field(FM_SETTING(DynamicRange),FM_SETTING_RECORD_MODE_BANK,3));
    assert(!field(FM_SETTING(Iso),FM_SETTING_LIVE,0));
    assert(!field(FM_SETTING(WhiteBalanceRed),FM_SETTING_LIVE,0));
    assert(!field(FM_SETTING(IsoAutoBase),FM_SETTING_ISO_AUTO_PROFILE,1));
    assert(!field(FM_SETTING(FilmSimulation),FM_SETTING_LIVE,0));
    assert(!field(FM_SETTING(WhiteBalanceRed),FM_SETTING_WHITE_BALANCE_MODE,12));
    assert(!field(FM_SETTING(IsoAutoBase),FM_SETTING_ISO_AUTO_RECORD_BANK,10));
    assert(field(FM_SETTING(Color),FM_SETTING_LIVE,0) == 56);
    struct FM_SettingRef color = {FM_SETTING(Color), FM_SETTING_LIVE,0,0};
    struct FM_StockSettingsExr2Field encoded;
    struct FM_SettingValue decoded;
    int stored;
    assert(FM_StockSettingsExr2_fieldEncode(color,(struct FM_SettingValue){FM_SETTING_STEP_TENTHS,{.number=10}},&encoded,&stored));
    assert(encoded.field == 56 && encoded.code_setting == 56 && stored == 7);
    assert(FM_StockSettingsExr2_fieldDecode(color,stored,&decoded));
    assert(decoded.form == FM_SETTING_STEP_TENTHS && decoded.number == 10);
    decoded.number = 999;
    assert(!FM_StockSettingsExr2_fieldDecode(color,8,&decoded));
    assert(decoded.number == 999);
    encoded = (struct FM_StockSettingsExr2Field){999,999};
    stored = 999;
    assert(!FM_StockSettingsExr2_fieldEncode(color,(struct FM_SettingValue){FM_SETTING_STEP_TENTHS,{.number=30}},&encoded,&stored));
    assert(encoded.field == 999 && encoded.code_setting == 999 && stored == 999);
    struct FM_StockSettingsExr2Field result;
    assert(!FM_StockSettingsExr2_resolveField((struct FM_SettingRef){FM_SETTING(Color), FM_SETTING_LIVE,0,1},&result));
    assert(FM_StockSettingsExr2_resolveField((struct FM_SettingRef){FM_SETTING(WhiteBalanceRed), FM_SETTING_WHITE_BALANCE_MODE,11,0},&result));
    assert(result.field == 119 && result.code_setting == 60);
}
/* Bounded fake dependencies exercise conversion/refusal separately from the
 * provider's own semantic catalog tests. */
bool FM_StockSettingsExr2_catalogKey(enum FM_SettingId id, struct FM_SettingValue value, uint32_t *key)
{ (void)id; if (value.form != FM_SETTING_STEP_TENTHS || value.number != 10) return false; *key = 1; return true; }
bool FM_StockSettingsExr2_catalogValue(enum FM_SettingId id, uint32_t key, struct FM_SettingValue *value)
{ (void)id; if (key != 1) return false; *value = (struct FM_SettingValue){FM_SETTING_STEP_TENTHS,{.number=10}}; return true; }
int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{ (void)setting; return from == 0 && to == 1 && value == 1 ? 7 : from == 1 && to == 0 && value == 7 ? 1 : 0x7ffffffe; }
