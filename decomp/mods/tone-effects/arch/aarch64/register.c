#include "capture.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_still_feature.h"

FM_FEATURE("TONE");

FM_STILL_PASS(still, FM_FEATURE_KEY, FM_LOOK_TONE, .pass = &FM_Tone_pass);
