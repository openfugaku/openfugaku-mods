/* No graphics pool on this body: no lease, and no address is the pool's. */
#include <stddef.h>
#include "../../include/target/fm_xp5_graphics_pool.h"

void *FM_Xp5GraphicsPool_lease(unsigned int bytes, unsigned int alignment)
{
    (void)bytes;
    (void)alignment;
    return NULL;
}

int FM_Xp5GraphicsPool_release(void *address)
{
    (void)address;
    return 0;
}

int FM_Xp5GraphicsPool_isUncached(const void *start, unsigned int bytes)
{
    (void)start;
    (void)bytes;
    return 0;
}
