/* EXR II resident apply marks: the running cycle total as groups 0 and 1 of
 * the resident part start and finish, in the boot timeline stage 2 cleared.
 * The resident link compiles this beside resident.c; stage 3 leaves the cycle
 * counter running into the stock boot that fires the triggers. */
#include <stdint.h>

#include "fm_boot_patch_resident.h"
#include "fm_boot_timeline.h"

void fm_boot_patch_group_mark(uint32_t group, uint32_t finished)
{
    if (group < 2u)
        fm_boot_timeline_mark((enum fm_boot_step)
            (FM_BOOT_STEP_RESIDENT_GROUP0 + 2u * group + (finished ? 1u : 0u)));
}
