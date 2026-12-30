#ifndef FM_LIGHT_LEAKS_PASS_H
#define FM_LIGHT_LEAKS_PASS_H

#include "fm_still_feature.h"
#include "x70_light_leaks.h"

typedef struct {
    int level, color, expired, random;
    unsigned int seed;      /* this picture's leak, 0 to draw one */
    bool small;             /* a small preview: the main picture's light, drawn at its size */
} FM_LeaksLook;

extern const FM_StillPass FM_LightLeaksPass;
bool FM_LightLeaksEnabled(const FM_LeaksLook *);
/* The seed of the picture about to be drawn. */
unsigned int FM_LightLeaksSeed(uintptr_t picture);

#endif
