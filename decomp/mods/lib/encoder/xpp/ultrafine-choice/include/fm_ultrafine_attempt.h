#ifndef FM_ULTRAFINE_ATTEMPT_H
#define FM_ULTRAFINE_ATTEMPT_H

#include <stdbool.h>

/* One quantization table build of a stock encoder request, as a body reads it from its request
 * and channel. */
struct FM_UltrafineAttempt {
    unsigned int kind;          /* 0 thumbnail, 1 primary, 2 secondary */
    unsigned int attempts, index;
    unsigned int width, height;
    unsigned int scale, option;
    unsigned int mode;          /* FM_ULTRAFINE_CHANGED, over the UI mode the record adds */
    unsigned int channel;
    unsigned int tag;           /* the descriptor's template: 4 for the still's primary */
};
#define FM_ULTRAFINE_CHANGED 0x100u

/* The stock scaler computes clamp((scale * option * base[i]) >> 10, 1, 255) and the largest base
 * coefficient of the three base tables is 121, so this scale with option 1 gives 1 for every
 * coefficient. */
#define FM_ULTRAFINE_SCALE 16u

/* False outside the UI modes (updater, JIG, power-on) and while no added quality is selected: the
 * caller then reads nothing of the request. */
bool FM_StillJpeg_ultrafineWatching(void);
/* The first attempt of a REC primary from the still template, the one to give all-ones tables.
 * Retries keep the stock scale sequence. A RAF preview can share all of this, so the caller also
 * needs its destination to own a main allocation. */
bool FM_StillJpeg_ultrafineFirstAttempt(const struct FM_UltrafineAttempt *attempt);
/* Keeps the attempt for the graph tests. */
void FM_StillJpeg_recordUltrafineAttempt(const struct FM_UltrafineAttempt *attempt);

#endif
