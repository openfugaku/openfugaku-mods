/* A provider with no camera behind it. */
#include <stddef.h>
#include "fm_exposure.h"
#include "provider.h"

FM_EVENT_DEFINE(FM_MovieShutterQuery);
FM_EVENT_DEFINE(FM_MovieShutterMissed);

static bool sensitivity_fixed;
static int unmet;

bool FM_Exposure_movieSensitivityFixed(void) { return sensitivity_fixed; }

static struct FM_ShutterRange asked(int frame_rate)
{
    struct FM_ShutterRange range = FM_SHUTTER_ANY;
    const struct FM_MovieShutterQuery query = {frame_rate, &range};
    FM_MovieShutterQuery_emit(&query);
    return range;
}

void provider_decide(const struct stock *stock, short *tv, short *gain)
{
    struct FM_ShutterRange range;
    sensitivity_fixed = stock->fixed_iso;
    unmet = 0;
    if (stock->mode != MODE_MOVIE || stock->fixed_iso || !stock->frame_rate) return;
    range = asked(stock->frame_rate);
    unmet = FM_Exposure_holdShutter(&range, GAIN_LIMIT, tv, gain);
}

void provider_publish(const struct stock *stock, int need)
{
    struct FM_MovieShutterMissed missed = {0};
    struct FM_ShutterRange range;
    sensitivity_fixed = stock->fixed_iso;
    if (!stock->frame_rate) return;
    range = asked(stock->frame_rate);
    if (stock->mode == MODE_MOVIE) missed.miss = stock->fixed_iso ? 0 : unmet;
    else if (stock->mode == MODE_APERTURE && !stock->fixed_iso) missed.miss = FM_Exposure_shutterMiss(&range, GAIN_LIMIT, need);
    FM_MovieShutterMissed_emit(&missed);
}
