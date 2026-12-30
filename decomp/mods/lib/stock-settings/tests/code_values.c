#include "fm_stock_settings_exr2.h"
#include "settings/setting_value_tables.h"
#include <assert.h>

static const struct s4_setting_code_row rows[] = {
    {{1, 2, 3}, 100}, {{4, 5, 6}, 0x7ffffffeu}, {{0xffff, 0xffff, 0xffff}, 0},
};
const struct s4_setting_code_row * const ui_setting_code_tables[0x380] = {[7] = rows};

int main(void)
{
    int value = 42;
    assert(FM_StockSettingsExr2_codeNumber(7, 0, &value) && value == 100);
    assert(!FM_StockSettingsExr2_codeNumber(7, 1, &value) && value == 100);
    assert(!FM_StockSettingsExr2_codeNumber(7, 2, &value));
    assert(!FM_StockSettingsExr2_codeNumber(8, 0, &value));
    assert(!FM_StockSettingsExr2_codeNumber(0x380, 0, &value));
    assert(!FM_StockSettingsExr2_codeNumber(7, 0, 0));
    return 0;
}
