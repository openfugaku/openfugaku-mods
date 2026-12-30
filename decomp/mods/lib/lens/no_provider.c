#include "fm_lens_provider.h"

/* Bodies whose focal length source is not located report it unknown; a
 * selected provider overrides this default. */
__attribute__((weak))
uint32_t FM_LensProvider_equivalentFocalLength(void)
{
    return 0;
}
