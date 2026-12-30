/* hardware-divide: the on/off decision only. lib/stock-routines replaces
 * stock's 64-bit divide on the bodies whose provider locates it. */
#include "fm_stock_routines.h"

bool FM_hardwareDivideActive(void)
{
    return FM_StockRoutines_divideReplaced();
}
