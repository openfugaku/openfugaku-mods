/* The scan's boot subscriber. Boot handlers stay in the code region; the scan is data text. */
#include "x70mod.h"
#include "fm_event.h"
#include "internal.h"

static void boot(void)
{
    FM_LutScan_boot();
}
FM_ON(FM_BootScreenOn, boot);
