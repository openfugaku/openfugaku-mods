/* A slice of 32 ms waits once, and work that never waited waits at its end. */
#include "focal_asset_work.h"
#include <assert.h>

static unsigned int now, waits;
static unsigned int clock_ms(void) { return now; }
static void wait_ticks(unsigned int ticks) { waits += ticks; now += 10u * ticks; }

int main(void)
{
    struct Focal_AssetWork work;
    now = 0xfffffff0u; /* across the clock's wrap */
    Focal_AssetWork_begin(&work, clock_ms, wait_ticks);
    now += 31u;
    Focal_AssetWork_yield(&work);
    assert(!waits && !work.yielded);
    now += 1u;
    Focal_AssetWork_yield(&work);
    assert(waits == 1u && work.yielded);
    Focal_AssetWork_yield(&work);
    Focal_AssetWork_end(&work);
    assert(waits == 1u);
    Focal_AssetWork_begin(&work, clock_ms, wait_ticks);
    Focal_AssetWork_end(&work);
    assert(waits == 2u);
    return 0;
}
