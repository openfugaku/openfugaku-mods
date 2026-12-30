/* The body's LARGE taps at 28 mm and gain (grain_shared.h), from its target's grain_large_taps: STRONG's three taps
 * and Q8 gain, then WEAK's. Each body's JPEG path sharpens and rounds after the grain, so they are fitted through
 * it. The X-E2 lists the X-E2S's (same sensor and JPEG
 * path); the X70 keeps its earlier taps, as the X-E2S's miss the X100VI's LARGE lag 3 through its emulated JPEG
 * (0.051 against 0.011); a body not yet measured lists the X100VI's 48, 28, 12 at gain 256. */
#include "grain_shared.h"
#include "gen/grain_target.generated.h"

unsigned int grain_large_taps(unsigned int soft, short taps[3])
{
    const unsigned int *set = &GRAIN_GRAIN_LARGE_TAPS[soft * 4u];
    taps[0] = (short)set[0];
    taps[1] = (short)set[1];
    taps[2] = (short)set[2];
    return set[3];
}
