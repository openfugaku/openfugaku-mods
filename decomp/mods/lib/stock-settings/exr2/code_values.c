/* Interpret the checked EXR II setting code table for a displayed number. */
#include "fm_stock_settings_exr2.h"
#include "settings/setting_value_tables.h"

enum { SETTING_LIMIT = 0x380u, CHOICE_LIMIT = 999u, NO_VALUE = 0x7ffffffeu };

bool FM_StockSettingsExr2_codeNumber(unsigned int setting, unsigned int key, int *out)
{
    const struct s4_setting_code_row *rows;
    if (!out || setting >= SETTING_LIMIT || !(rows = ui_setting_code_tables[setting])) return false;
    for (unsigned int index = 0; index <= CHOICE_LIMIT; ++index) {
        const struct s4_setting_code_row *row = &rows[index];
        if ((unsigned int)row->values[0] == 0xffffu &&
            (unsigned int)row->values[1] == 0xffffu &&
            (unsigned int)row->values[2] == 0xffffu) return false;
        if (index == key) {
            if (row->reserved == NO_VALUE) return false;
            *out = (int)row->reserved;
            return true;
        }
    }
    return false;
}
