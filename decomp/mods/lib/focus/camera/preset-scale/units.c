#include "fm_focus_scale_units.h"

int FM_FocusScale_metersToScalar(double meters, unsigned int *scalar)
{
    unsigned int result;
    double rounded;
    if (!scalar || !(meters >= 0) || meters > FM_FOCUS_SCALE_MAXIMUM / 1000.0)
        return 0;
    if (meters == 0) result = FM_FOCUS_SCALE_INFINITY;
    else {
        rounded = meters * 1000.0 + 0.5;
        if (rounded < 1 || rounded >= FM_FOCUS_SCALE_INFINITY) return 0;
        result = (unsigned int)rounded;
    }
    *scalar = result;
    return 1;
}

int FM_FocusScale_scalarToMeters(unsigned int scalar, double *meters)
{
    if (!meters || !scalar || scalar > FM_FOCUS_SCALE_INFINITY) return 0;
    *meters = scalar == FM_FOCUS_SCALE_INFINITY ? 0 : scalar / 1000.0;
    return 1;
}
