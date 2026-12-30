#include "fm_capture_progress.h"

/* A normal build must neither read the counters nor require a recorder. */
int main(void)
{
    unsigned reads = 0;
    FM_CaptureBoundaryReached(++reads);
    FM_CapturePassProgress(++reads, FM_PHASE_CACHE, ++reads);
    FM_CaptureBandProgress(++reads, FM_PHASE_ROWS);
    return reads != 0;
}
