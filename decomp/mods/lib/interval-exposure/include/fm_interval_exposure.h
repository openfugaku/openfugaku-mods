#ifndef FM_INTERVAL_EXPOSURE_H
#define FM_INTERVAL_EXPOSURE_H

#include <stdbool.h>
#include <stdint.h>

/* EXPOSURE SMOOTHING, after the X-T4 2.12 (0x22af430 reset, 0x22e4214 push,
 * 0x23632fc apply). Brightness is signed centi-EV. */
#define FM_INTERVAL_EXPOSURE_FRAMES 15

struct FM_IntervalExposure {
    int16_t history[FM_INTERVAL_EXPOSURE_FRAMES];  /* newest first */
    int32_t frames;                                /* entries in the history */
    int32_t metered;                               /* the last value metered */
    uint32_t taken;                                /* the frame counter at that value */
    bool running;
};

/* The value to publish for one metered now: the mean of the history plus
 * weight percent of the value's difference from it. The first call of a run
 * starts an empty history, which changes nothing. taken is any counter that
 * changes when a frame of the run is finished; the value metered for that
 * frame then joins the history. */
int FM_IntervalExposure_smooth(struct FM_IntervalExposure *run, int value, uint32_t taken, int weight);
/* The arithmetic alone, over the history as it is; its own function, so that
 * a check can watch each value it is given. */
int FM_IntervalExposure_apply(const struct FM_IntervalExposure *run, int value, int weight);
void FM_IntervalExposure_end(struct FM_IntervalExposure *run);

/* INTERVAL PRIORITY MODE, after the X100VI 1.31 (manual p.166: exposures are
 * not longer than the interval). The slowest Tv whose exposure fits in
 * `seconds` (>= 1), in centi-APEX, 100 x log2(1/seconds), as AE publishes it:
 * the smallest integer >= -100 x log2(seconds). */
int FM_IntervalExposure_slowestTv(uint32_t seconds);

/* Whether the still about to be taken belongs to the run. The camera clears
 * the run's state and count before the last still's request, so the still
 * after `count` reached times - 1 is the run's last. counted is the caller's,
 * 0 at first. */
bool FM_IntervalExposure_still(int32_t *counted, bool active, int count, int times);

#endif
