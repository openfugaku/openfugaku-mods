/* live-view-speedups: the on/off decision only. lib/stock-routines replaces
 * stock's live-view exposure steps on the bodies whose provider locates them. */
#include "fm_stock_routines.h"

bool FM_liveViewSpeedupsActive(void)
{
    return FM_StockRoutines_liveViewReplaced();
}
