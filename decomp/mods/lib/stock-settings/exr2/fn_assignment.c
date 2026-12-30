/* Stock's Fn accessor uses the currently selected assignment button. */
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"

extern int ui_setting_availability(unsigned int setting, unsigned int key);
extern unsigned int ui_setting_current_value(unsigned int setting);
extern void ui_apply_setting(unsigned int setting, unsigned int value_code);
extern void ui_input_swap_state(int state);

unsigned int FM_StockSettingsExr2_fnButton(void)
{
    return *(const volatile unsigned char *)FUJIMOD_NATIVE_FN_OPERATION_ADDRESS;
}

unsigned int FM_StockSettingsExr2_fnCurrent(unsigned int setting, unsigned int button)
{
    if (button > UINT8_MAX) return FM_STOCK_SETTINGS_EXR2_NO_KEY;
    volatile unsigned char *operation = (volatile unsigned char *)FUJIMOD_NATIVE_FN_OPERATION_ADDRESS;
    unsigned char saved = *operation;
    *operation = (unsigned char)button;
    unsigned int key = ui_setting_current_value(setting);
    *operation = saved;
    return key;
}

int FM_StockSettingsExr2_fnStatus(unsigned int setting, unsigned int button, uint32_t key)
{
    if (button > UINT8_MAX) return -1;
    volatile unsigned char *operation = (volatile unsigned char *)FUJIMOD_NATIVE_FN_OPERATION_ADDRESS;
    unsigned char saved = *operation;
    *operation = (unsigned char)button;
    int status = ui_setting_availability(setting, key);
    *operation = saved;
    return status;
}

bool FM_StockSettingsExr2_fnAllows(unsigned int setting, unsigned int button, uint32_t key)
{ int status = FM_StockSettingsExr2_fnStatus(setting, button, key); return status >= 0 && status < 2; }

bool FM_StockSettingsExr2_fnApply(unsigned int setting, unsigned int button, uint32_t key)
{
    if (button > UINT8_MAX) return false;
    volatile unsigned char *operation = (volatile unsigned char *)FUJIMOD_NATIVE_FN_OPERATION_ADDRESS;
    unsigned char saved = *operation;
    *operation = (unsigned char)button;
    if (ui_setting_availability(setting, key) >= 2) {
        *operation = saved;
        return false;
    }
    ui_apply_setting(setting, key);
    ui_input_swap_state(0);
    *operation = saved;
    return true;
}
