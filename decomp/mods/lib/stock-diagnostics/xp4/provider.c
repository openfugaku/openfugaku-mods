#include <stdint.h>
#include "../include/fm_stock_diagnostics.h"
#include "stock_diagnostics_xp4_target.generated.h"

/* Stock's shutter driver adds to the word; this only reads it. */
int FM_StockDiagnostics_shutterCount(unsigned int *count)
{
    *count = *(volatile const uint32_t *)STOCK_DIAGNOSTICS_XP4_STOCK_SHUTTER_COUNT;
    return 1;
}
