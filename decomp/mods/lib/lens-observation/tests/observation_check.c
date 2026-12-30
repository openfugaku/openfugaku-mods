#include <assert.h>
#include "fm_lens_observation.h"

/* Handles cross the lens and exposure API by value on both target widths. */
_Static_assert(sizeof(FM_LensMount) == sizeof(uint32_t), "mount width");
_Static_assert(sizeof(FM_ReportedAperture) == 2 * sizeof(uint32_t), "observation width");

int main(void)
{
    FM_ReportedAperture missing = {0};
    FM_ReportedAperture measured = {{1}, 1};
    FM_ReportedAperture remounted = {{2}, 1};
    assert(!missing.mount.value && !missing.sequence);
    assert(measured.sequence == remounted.sequence && measured.mount.value != remounted.mount.value);
    return 0;
}
