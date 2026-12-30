#include "fm_lens.h"
#include "fm_lens_provider.h"

uint32_t FM_Lens_equivalentFocalLength(void)
{
    return FM_LensProvider_equivalentFocalLength();
}
