#ifndef SMOOTH_SKIN_STILL_PASS_H
#define SMOOTH_SKIN_STILL_PASS_H
#include "fm_still_passes.h"

extern const FM_StillPass FM_SmoothSkinStillPass;
/* Last shot: 0 applied, 3 stopped, 5 raster refused, 6 repeated encode, 7 working memory refused. */
extern unsigned int smooth_skin_shots, smooth_skin_last_status, smooth_skin_last_level, smooth_skin_last_width;
#endif
