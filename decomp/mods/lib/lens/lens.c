#include "fm_lens.h"
#include "fm_lens_link.h"

bool FM_Lens_readIdentity(FM_LensMount *mount, uint8_t *bytes,
                          size_t capacity, size_t *size)
{
    return FM_LensLink_readIdentity(mount, bytes, capacity, size);
}
