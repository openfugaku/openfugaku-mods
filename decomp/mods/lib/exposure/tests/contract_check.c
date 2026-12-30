/* What fm_exposure.h promises a feature, for every provider. */
#include <assert.h>
#include <stddef.h>
#include "fm_exposure.h"
#include "provider.h"

#define TV_180_AT_24P 558

static int asked_rate, limited_to, told[2], tellings;

/* Two features: one with a limit, one that has none now. */
static void limit(const struct FM_MovieShutterQuery *query)
{
    asked_rate = query->frame_rate;
    if (limited_to) FM_Exposure_limitShutter(query->range, limited_to, limited_to);
}
static void missed(const struct FM_MovieShutterMissed *event) { told[0] = event->miss; ++tellings; }
static void missed_too(const struct FM_MovieShutterMissed *event) { told[1] = event->miss; }
static void no_limit(const struct FM_MovieShutterQuery *query) { (void)query; }
FM_ON(FM_MovieShutterQuery, limit);
FM_ON(FM_MovieShutterQuery, no_limit);
FM_ON(FM_MovieShutterMissed, missed);
FM_ON(FM_MovieShutterMissed, missed_too);

static void decides(struct stock stock, short tv, short gain, short tv_after, short gain_after)
{
    /* Stock repeats decisions. */
    for (int pass = 0; pass < 2; ++pass) {
        provider_decide(&stock, &tv, &gain);
        assert(tv == tv_after && gain == gain_after);
    }
}

/* What live view tells of a recording that will need `need`. */
static int predicts(struct stock stock, int need)
{
    told[0] = told[1] = 9999;
    provider_publish(&stock, need);
    assert(told[0] == told[1]);
    return told[0];
}

int main(void)
{
    const struct stock movie = {MODE_MOVIE, 24, false, 280}, live = {MODE_APERTURE, 24, false, 280};
    struct stock stock;
    short tv = 664, gain = 200;

    provider_decide(&movie, &tv, &gain);
    assert(tv == 664 && gain == 200);

    decides(movie, 664, 200, 664, 200);                      /* no limit now */
    assert(asked_rate == 24);

    limited_to = TV_180_AT_24P;
    decides(movie, 664, 200, TV_180_AT_24P, 94);
    provider_publish(&movie, 389);
    assert(told[0] == 0 && told[1] == 0);

    /* A recording is told when the gain cannot follow, and cleared after it. */
    provider_decide(&movie, &(short){664}, &(short){40});
    provider_publish(&movie, 389);
    assert(told[0] < 0 && told[1] == told[0]);
    provider_decide(&movie, &(short){450}, &(short){280});
    provider_publish(&movie, 389);
    assert(told[0] > 0);
    provider_decide(&live, &(short){664}, &(short){200});
    provider_publish(&movie, 389);
    assert(told[0] == 0);

    /* Only recordings with automatic sensitivity are held. */
    stock = live;
    decides(stock, 664, 200, 664, 200);
    stock = movie;
    stock.fixed_iso = true;
    decides(stock, 664, 200, 664, 200);
    provider_publish(&stock, 389);
    assert(told[0] == 0);
    assert(FM_Exposure_movieSensitivityFixed());

    /* Live view at a fixed aperture: whatever that aperture is. */
    stock = live;
    static const unsigned int f_numbers[] = {0, 140, 280, 800, 2200};
    for (unsigned int i = 0; i < sizeof f_numbers / sizeof *f_numbers; ++i) {
        stock.f_number = f_numbers[i];
        assert(predicts(stock, 389) == 0);
        assert(predicts(stock, 200) == 58);
        assert(predicts(stock, 600) == -42);
    }
    assert(!FM_Exposure_movieSensitivityFixed());

    /* Live view cannot tell: the camera chooses the aperture, or the owner the shutter or the sensitivity. */
    stock.mode = MODE_PROGRAM;
    assert(predicts(stock, 200) == 0);
    stock.mode = MODE_SHUTTER;
    assert(predicts(stock, 200) == 0);
    stock.mode = MODE_MANUAL;
    assert(predicts(stock, 200) == 0);
    stock = live;
    stock.fixed_iso = true;
    assert(predicts(stock, 200) == 0);

    /* No limit now: told, and nothing misses. */
    limited_to = 0;
    tellings = 0;
    assert(predicts(live, 200) == 0 && tellings == 1);
    return 0;
}
