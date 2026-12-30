/* ULTRAFINE JPEG: as qualities of stock's IMAGE QUALITY (lib/ultrafine). */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_ultrafine.h"

#if FM_ULTRAFINE_SWITCH
FM_FEATURE("ULTRAFINE JPEG");
#else
FM_FEATURE("ULTRAFINE");

static void offer(void) { FM_Ultrafine_offer(!FM_FEATURE_HIDDEN()); }
FM_ON(FM_BootSettings, offer);
FM_ON(FM_FeaturesChanged, offer);
#endif
