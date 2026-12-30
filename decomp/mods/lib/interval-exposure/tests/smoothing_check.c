#include <assert.h>
#include "fm_interval_exposure.h"

enum { WEIGHT = 50, FRAMES = FM_INTERVAL_EXPOSURE_FRAMES };

int main(void)
{
    struct FM_IntervalExposure s = {{0}, 0, 0, 0, false};
    unsigned int taken = 7;
    int i;
    /* The first frame is unchanged, whatever the counter reads. */
    assert(FM_IntervalExposure_smooth(&s, 650, taken, WEIGHT) == 650);
    assert(FM_IntervalExposure_smooth(&s, 700, taken, WEIGHT) == 700);
    /* That frame was taken at 700. Mean 700, current 900: 700 + 0.5 x 200. */
    assert(FM_IntervalExposure_smooth(&s, 900, ++taken, WEIGHT) == 800);
    /* mean 800, current 500: 800 + 0.5 x -300. */
    assert(FM_IntervalExposure_smooth(&s, 500, ++taken, WEIGHT) == 650);
    assert(s.frames == 2 && s.history[0] == 900 && s.history[1] == 700);
    /* Further reports of the same frame do not add to the history. */
    assert(FM_IntervalExposure_smooth(&s, 500, taken, WEIGHT) == 650 && s.frames == 2);
    /* The history keeps the newest frames. */
    for (i = 0; i < FRAMES + 5; ++i) (void)FM_IntervalExposure_smooth(&s, -100 * i, ++taken, WEIGHT);
    /* The mean of -500..-1900 is -1200; current -1000: -1200 + 0.5 x 200. */
    assert(FM_IntervalExposure_smooth(&s, -1000, ++taken, WEIGHT) == -1100);
    assert(s.frames == FRAMES);
    assert(s.history[0] == -100 * (FRAMES + 4) && s.history[FRAMES - 1] == -500);
    /* Another run starts with no history. */
    FM_IntervalExposure_end(&s);
    assert(FM_IntervalExposure_smooth(&s, 300, taken, WEIGHT) == 300 && !s.frames);
    return 0;
}
