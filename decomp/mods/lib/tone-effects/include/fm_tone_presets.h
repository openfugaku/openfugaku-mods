#ifndef FM_TONE_PRESETS_H
#define FM_TONE_PRESETS_H

#include "x70_tone_fx.h"

enum { FM_TONE_PRESETS = 9 };

typedef struct {
    int vignette, rolloff, split;
} FM_ToneLook;

int FM_Tone_active(FM_ToneLook look);
int FM_Tone_prepare(FM_ToneLook look, unsigned int aperture_100, unsigned int width,
                    unsigned int height, struct x70_tone_tables *tables);

#endif
