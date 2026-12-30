#include <assert.h>
#include <stdint.h>

#include "../scanout.h"
#include "fm_caches.h"

volatile unsigned char ui_mode;
volatile unsigned char boot_complete;

static unsigned int invalidations;

int (FM_Caches_transfer)(const void *start, unsigned int bytes, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags)
{
    static const unsigned int lengths[] = {1048576u, 1048576u, 360448u};
    (void)flags;
    assert(kind == FM_CACHES_INVALIDATE);
    assert(invalidations < sizeof lengths / sizeof lengths[0]);
    assert((uintptr_t)start == 0x10000000u + invalidations * 1048576u);
    assert(bytes == lengths[invalidations++]);
    return 1;
}

int main(void)
{
    boot_complete = 1;
    assert(!FM_xpp_scanout_boot_ready());
    ui_mode = 3;
    boot_complete = 0;
    assert(!FM_xpp_scanout_boot_ready());
    boot_complete = 1;
    assert(FM_xpp_scanout_boot_ready());
    assert(FM_xpp_scanout_claim_back() == 0x10000000u && invalidations == 3);
    ui_mode = 5;
    boot_complete = 0;
    assert(FM_xpp_scanout_boot_ready());
    return 0;
}
