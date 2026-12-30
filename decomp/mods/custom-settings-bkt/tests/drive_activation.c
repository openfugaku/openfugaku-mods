/* X70 1.10: stock accepts the 0x270 write, but the active 0x268 DRIVE
 * category must also become 6 before the mod can own the capture plan. */
#include "../drive_activation.h"
#include <assert.h>

static unsigned int writes, drive;
static bool blocked, switch_drive;

int ui_setting_availability(unsigned int setting, unsigned int key)
{
    assert(setting == 0x270);
    (void)key;
    return blocked ? 2 : 0;
}

void ui_apply_setting(unsigned int setting, unsigned int key)
{
    assert(setting == 0x270 && !key);
    ++writes;
    if (switch_drive) drive = 6;
}

unsigned int ui_setting_current_value(unsigned int setting)
{
    assert(setting == 0x268);
    return drive;
}

unsigned int FM_StockSettingsTest_status(void) { return 0x13; }
unsigned int dispatch_current_task(void) { return 1; }
unsigned char interface_core_index(void) { return 0; }
int ui_setting_get_current_profile_value(int setting, int image)
{ (void)setting; (void)image; assert(0); return 0; }
void ui_setting_set_current_profile_value(int setting, int value, int image)
{ (void)setting; (void)value; (void)image; assert(0); }

int ui_setting_get_current_profile_value_forward(int setting, int image)
{ return ui_setting_get_current_profile_value(setting, image); }
void ui_setting_set_current_profile_value_forward(int setting, int value, int image)
{ ui_setting_set_current_profile_value(setting, value, image); }
int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{ (void)setting; (void)value; (void)from; (void)to; assert(0); return 0; }

int main(void)
{
    blocked = true;
    assert(!commit_bracket() && !writes);
    blocked = false;
    assert(!commit_bracket() && writes == 1);
    switch_drive = true;
    assert(commit_bracket() && writes == 2);
    return 0;
}
