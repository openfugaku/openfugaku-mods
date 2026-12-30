/* Stock's own table of nominal and actual shutter values. */
#include "x70mod.h"
#include "../../include/fm_exposure_shutter.h"
#include "ui/record/ui_input_settings.h"

enum { SLOWEST = 13, FASTEST = 74, ELECTRONIC_SLOWEST = 28 };   /* 30 s, 1/32000 s, 1 s */

extern int conversion_lookup_numeric_index(int step, int actual);

int FM_Exposure_shutterStep(void)
{
    int step = (int)ui_input_settings.field_00b0;
    return step >= SLOWEST && step <= FASTEST ? step : 0;
}

int FM_Exposure_shutterTv(int step, int actual) { return conversion_lookup_numeric_index(step, actual); }

void FM_Exposure_electronicSteps(int *first, int *last)
{
    *first = ELECTRONIC_SLOWEST;
    *last = FASTEST;
}
