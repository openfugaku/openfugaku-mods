#ifndef FM_TONE_EFFECTS_PASS_H
#define FM_TONE_EFFECTS_PASS_H

#include "fm_still_passes.h"
#include "x70_tone_fx.h"

typedef struct {
    struct x70_tone_settings settings;
    unsigned int f_number;
    int mono;
} FM_ToneShot;

bool FM_ToneReadShot(FM_StillOrigin, FM_ToneShot *);

#endif
