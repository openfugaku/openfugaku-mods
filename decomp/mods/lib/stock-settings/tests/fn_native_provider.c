#include "provider.h"
#include "fm_stock_settings_exr2.h"
#include <assert.h>
#include <limits.h>
#include <string.h>

struct Node;
struct Child { int key; const struct Node *node; };
struct Node { uint32_t prefix[6]; const struct Child *children; const void *records; };
unsigned char test_fn_buttons[sizeof(struct Node)] __attribute__((aligned(8)));
unsigned char test_fn_selector;
static uint32_t selected[2] = {4, 6};
static unsigned int last_setting;

unsigned int FM_StockSettingsTest_status(void) { return 0x13; }
unsigned int dispatch_current_task(void) { return 1; }
unsigned char interface_core_index(void) { return 0; }
int ui_setting_get_current_profile_value(int setting, int index)
{ (void)setting; (void)index; assert(0); return 0; }
void ui_setting_set_current_profile_value(int setting, int value, int index)
{ (void)setting; (void)value; (void)index; assert(0); }
int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{ (void)setting; (void)value; (void)from; (void)to; assert(0); return 0; }
unsigned int FM_StockSettingsExr2_lcdCurrent(unsigned int setting) { (void)setting; return 0; }
unsigned int ui_setting_current_value(unsigned int setting)
{ last_setting = setting; return selected[test_fn_selector]; }
int ui_setting_availability(unsigned int setting, unsigned int key)
{ last_setting = setting; return key == 6 && test_fn_selector == 1 ? 2 : 0; }
void ui_apply_setting(unsigned int setting, unsigned int key)
{ last_setting = setting; selected[test_fn_selector] = key; }
void ui_input_swap_state(int state) { assert(state == 0); }

int main(void)
{
    static const struct Child entries[] = {{4, 0}, {6, 0}, {47, 0}, {INT_MAX - 1, 0}};
    static const unsigned char records[3 * 32] = {0};
    struct Node assignment = {{0, 0, 402}, entries, records};
    struct Child buttons[] = {{0, &assignment}, {1, &assignment}, {INT_MAX - 1, 0}};
    struct Node root = {{0}, buttons, 0};
    memcpy(test_fn_buttons, &root, sizeof root);
    struct FM_StockSettings *service = FM_StockSettingsBody();
    struct FM_SettingRef first = {FM_SETTING(FnAssignment), FM_SETTING_FUNCTION_BUTTON, 1, 0};
    struct FM_SettingRef second = {FM_SETTING(FnAssignment), FM_SETTING_FUNCTION_BUTTON, 2, 0};
    struct FM_SettingRead read;
    struct FM_SettingChoice choice;
    test_fn_selector = 1;
    assert(FM_StockSettingsRead(service, first, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 4 && read.choice_count == 3 && test_fn_selector == 1);
    assert(last_setting == 402);
    /* Q/Fn replaces the node with a registered setting for mod choices. */
    FM_SettingRevision original = read.revision;
    assignment.prefix[2] = 900;
    assert(FM_StockSettingsChoice(service, first, original, 0, &choice) == FM_SETTING_READ_STALE);
    assert(FM_StockSettingsRead(service, first, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    assert(FM_StockSettingsChoice(service, first, read.revision, 2, &choice) == FM_SETTING_READ_OK &&
        choice.key == 47 && choice.availability.allowed && last_setting == 900);
    struct FM_SettingRequest request = FM_StockSettingsApply(service, first,
        (struct FM_SettingSelection){47, read.revision});
    assert(request.admission == FM_SETTING_ACCEPTED && selected[0] == 47 && selected[1] == 6 &&
        test_fn_selector == 1 && last_setting == 900);
    assert(FM_StockSettingsRead(service, second, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    assert(FM_StockSettingsChoice(service, second, read.revision, 1, &choice) == FM_SETTING_READ_OK &&
        !choice.availability.allowed && test_fn_selector == 1);
    return 0;
}

int ui_setting_get_current_profile_value_forward(int setting, int index)
{ (void)setting; (void)index; return 0; }
void ui_setting_set_current_profile_value_forward(int setting, int value, int index)
{ (void)setting; (void)value; (void)index; }
