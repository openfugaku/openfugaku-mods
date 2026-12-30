/* NOISE REDUCTION levels below stock's lowest: on engines with levels of
 * their own (lib/noise-floor names them) as more rows of stock's setting. */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_noise_floor.h"

#if FM_NOISE_FLOOR_STOCK == -2
FM_FEATURE("NOISE REDUCTION -3/-4");
#else
FM_FEATURE("HIGH ISO NR BELOW -4");
#endif

#if !FM_NOISE_FLOOR_GAIN
static void offer(void) { FM_NoiseFloor_offer(!FM_FEATURE_HIDDEN()); }
FM_ON(FM_BootSettings, offer);
FM_ON(FM_FeaturesChanged, offer);
#endif
