#include "../../StockDisplay.h"
#include "../../../lib/osd-capture/include/fm_osd_capture.h"
#include "x70mod.h"

#define PROBE __attribute__((section(".text.x70mod_runtime")))

PROBE void Focalized_osdCaptureProbeBegin(void)
{
    (void)Focalized_stockDisplayClaim();
}
X70_TOOL_ENTRY(Focalized_osdCaptureProbeBegin);

PROBE void Focalized_osdCaptureProbeEnd(void)
{
    FM_OSDCapture_release();
}
X70_TOOL_ENTRY(Focalized_osdCaptureProbeEnd);
