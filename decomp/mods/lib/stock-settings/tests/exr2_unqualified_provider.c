/* A body whose facts name no stock setting describes none and never calls stock. */
#include "provider.h"
#include <assert.h>

unsigned int FM_StockSettingsTest_status(void) { return 0x13; }
unsigned int dispatch_current_task(void) { return 1; }
unsigned char interface_core_index(void) { return 0; }
uint32_t FM_StockSettingsExr2_lcdCurrent(unsigned int setting)
{ (void)setting; assert(0); return 0; }
int ui_setting_availability(unsigned int setting, unsigned int key)
{ (void)setting; (void)key; assert(0); return 0; }
void ui_apply_setting(unsigned int setting, unsigned int key)
{ (void)setting; (void)key; assert(0); }
unsigned int ui_setting_current_value(unsigned int setting)
{ (void)setting; assert(0); return 0; }
int ui_setting_get_current_profile_value(int setting, int index)
{ (void)setting; (void)index; assert(0); return 0; }
void ui_setting_set_current_profile_value(int setting, int value, int index)
{ (void)setting; (void)value; (void)index; assert(0); }
int ui_setting_get_current_profile_value_forward(int setting, int index)
{ (void)setting; (void)index; assert(0); return 0; }
void ui_setting_set_current_profile_value_forward(int setting, int value, int index)
{ (void)setting; (void)value; (void)index; assert(0); }
int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{ (void)setting; (void)value; (void)from; (void)to; assert(0); return 0; }

int main(void)
{
    struct FM_StockSettings *settings = FM_StockSettingsBody();
    struct FM_SettingRead read;
    assert(settings);
    assert(FM_StockSettingsRestoreFocalLength(0) == FM_SETTING_SYNC_FAILED);
    enum FM_FramingGuide guide;
    assert(!FM_StockSettingsReadGuide(settings, &guide));
    assert(!FM_StockSettingsCommitGuide(settings, FM_GUIDE_GRID_9));
#define SETTING_ENTRY(name) FM_SETTING(name),
    static const struct FM_StockSetting *const all[] = {FM_STOCK_SETTINGS(SETTING_ENTRY)};
#undef SETTING_ENTRY
    for (size_t i = 0; i < sizeof all / sizeof all[0]; ++i) {
        struct FM_SettingRef ref = {all[i], FM_SETTING_LIVE, 0, 0};
        assert(FM_StockSettings_providerDescribe(settings, all[i]).support[FM_SETTING_READ] != FM_SETTING_SUPPORTED);
        assert(FM_StockSettingsRead(settings, ref, FM_SETTING_UI_READ, &read) != FM_SETTING_READ_OK);
    }
    return 0;
}
