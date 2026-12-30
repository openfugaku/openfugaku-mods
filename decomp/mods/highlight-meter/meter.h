#ifndef HIGHLIGHT_METER_H
#define HIGHLIGHT_METER_H

struct highlight_gr_result {
    float mean,reference,peaks[3],tail,floor,brightness;
};
/* Where the brightest region lands: LOW the GR III's 2 EV above middle gray, HIGH at middle gray. */
enum { HIGHLIGHT_GR_LEVEL_LOW = 0, HIGHLIGHT_GR_LEVEL_HIGH = 1 };
/* A body that offers the choice (fm_photometry_choices.h) holds it in level.c. */
#include "fm_photometry_choices.h"
#if FM_PHOTOMETRY_CHOICES_LEVEL
extern volatile int highlight_gr_level;
#else
#define highlight_gr_level HIGHLIGHT_GR_LEVEL_LOW
#endif
int highlight_gr_meter(const short *luma,int baseline,int origin,struct highlight_gr_result *out);
#endif
