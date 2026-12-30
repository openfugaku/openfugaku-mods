/* Counter pulses = -119 + 267 f^2 / (u - f) with f in mm (the X70 lens model,
 * lib/hyperfocal), so u - f = 267 f^2 / span, 91380750 um / span for
 * f = 18.5 mm. */
#include "fixed_lens.h"
#include "fm_hyperfocal_x70.h"

unsigned int FM_FocusX70_distance(int pulses)
{
    unsigned long long focal_um = (unsigned long long)FM_FOCUS_X70_FOCAL_TENTHS * 100u;
    unsigned long long span;
    unsigned long long distance_um;

    if (pulses <= FM_HYPERFOCAL_INFINITY_PULSES)
        return 0;
    span = (unsigned long long)(pulses - FM_HYPERFOCAL_INFINITY_PULSES);
    distance_um = focal_um + (unsigned long long)FM_HYPERFOCAL_PULSES_PER_MM * focal_um * focal_um /
                  1000u / span;
    return distance_um >= 100000000ull ? 0u : (unsigned int)((distance_um + 500u) / 1000u);
}
