#include <assert.h>
#include <math.h>
#include "fm_interval_exposure.h"

int main(void)
{
    unsigned int s;
    int counted = 0;
    assert(FM_IntervalExposure_slowestTv(1) == 0);
    assert(FM_IntervalExposure_slowestTv(2) == -100);
    assert(FM_IntervalExposure_slowestTv(4) == -200);
    assert(FM_IntervalExposure_slowestTv(30) == -490);   /* 2^4.90 = 29.9 s fits */
    for (s = 1; s <= 99 * 3600 + 59 * 60 + 59; s += s < 4096 ? 1 : 997) {
        int tv = FM_IntervalExposure_slowestTv(s);
        assert(pow(2.0, -tv / 100.0) <= s + 1e-9);         /* fits */
        assert(pow(2.0, -(tv - 1) / 100.0) > s - 1e-9);    /* and is the slowest that does */
    }
    /* A run of three: the last still comes after the state was cleared. */
    assert(!FM_IntervalExposure_still(&counted, false, 0, 3));
    assert(FM_IntervalExposure_still(&counted, true, 0, 3));
    assert(FM_IntervalExposure_still(&counted, true, 1, 3));
    assert(FM_IntervalExposure_still(&counted, true, 2, 3));
    assert(FM_IntervalExposure_still(&counted, false, 0, 3));
    assert(!FM_IntervalExposure_still(&counted, false, 0, 3));
    /* A canceled run has no last still. */
    assert(FM_IntervalExposure_still(&counted, true, 1, 9));
    assert(!FM_IntervalExposure_still(&counted, false, 0, 9));
    return 0;
}
