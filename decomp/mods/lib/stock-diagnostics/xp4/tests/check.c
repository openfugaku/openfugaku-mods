/* The count is the located word and nothing beside it, read each time it is asked for, up to the 0xffffffff where stock stops. */
#include <assert.h>
#include <stdint.h>
#include "../../include/fm_stock_diagnostics.h"

uint32_t check_record[3] = {0x11111111u, 0, 0x22222222u};

static unsigned int asked(void)
{
    unsigned int count = 7;
    assert(FM_StockDiagnostics_shutterCount(&count) == 1);
    return count;
}

int main(void)
{
    assert(asked() == 0);
    check_record[1] = 21;
    assert(asked() == 21);
    check_record[1] = 0xffffffffu;
    assert(asked() == 0xffffffffu);
    return 0;
}
