#include "fm_stock_settings_exr2.h"
#include <assert.h>

int main(void)
{
    uint32_t key = 99;
    assert(!FM_StockSettingsExr2_qualityName(0));
    assert(!FM_StockSettingsExr2_qualityKey("fine", &key));
    assert(key == 99);
    return 0;
}
