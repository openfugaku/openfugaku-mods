/* Limit the shutter speeds automatic exposure uses. Only sensitivity follows;
 * the aperture is never traded. */
#ifndef FM_EXPOSURE_H
#define FM_EXPOSURE_H

#include <stdbool.h>
#include "fm_event.h"
#include "fm_shutter_range.h"

/* Stock is choosing the exposure of a recorded movie frame with automatic
 * sensitivity, or live view is predicting one for FM_MovieShutterMissed. A
 * subscriber narrows `range` with FM_Exposure_limitShutter; with no limit now
 * it does nothing. The shutter then stays in the range, and a frame whose
 * sensitivity cannot follow is darker or brighter than stock's. frame_rate is
 * nominal: 24, 25, 30, 50 or 60.
 *
 * It is emitted on stock's exposure tasks, and on EXR II those run on both
 * cores: the solver's round on core 1, the setups and the per-frame refresh
 * on CPU0. Every subscriber is therefore core-1 code, and the build checks it
 * as such (decomp/mods/CROSS_CORE.md): integer only, and the state it reads is
 * X70_SHARED with one writer. Stock repeats decisions, so the same frame may
 * be asked about any number of times, from either core: answer from state
 * already held, change none, and do not block, log or call stock setters. */
struct FM_MovieShutterQuery {
    int frame_rate;
    struct FM_ShutterRange *range;
};
FM_EVENT(FM_MovieShutterQuery, FM_EVENT_TASK, "stock's exposure tasks, on either core", 0, 0);

/* After stock's exposure decisions, how far a movie with the limits asked for
 * misses the light, in centi-EV of sensitivity: above 0 too dark, below 0 too
 * bright, 0 when it fits or cannot be known (a shutter or sensitivity the
 * owner fixed, before a recording an aperture the camera chooses, no limit
 * now). All limits together decide it, and every subscriber gets the same
 * value. In live view it predicts a recording started now; during one it
 * estimates the frame's from the gain the hold could not give. It runs on
 * stock's exposure publication, on CPU0, and may come several times a second
 * with the same value: act only when what the feature shows changes, and do
 * not block. */
struct FM_MovieShutterMissed {
    int miss;
};
FM_EVENT(FM_MovieShutterMissed, FM_EVENT_TASK, "stock's exposure publication", 0, 0);

/* True while the owner chose a movie sensitivity. Sensitivity cannot follow
 * the shutter then, so no limit is asked. */
bool FM_Exposure_movieSensitivityFixed(void);

#endif
