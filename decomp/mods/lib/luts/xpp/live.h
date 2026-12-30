#ifndef FM_LUTS_XPP_LIVE_H
#define FM_LUTS_XPP_LIVE_H

#include "../include/fm_luts_provider.h"
#include "../include/fm_lut_live_companion.h"

/* Republish the owned REC live color (the LUT in effect or its base changed). */
void FM_LutLive_refresh(void);

#endif
