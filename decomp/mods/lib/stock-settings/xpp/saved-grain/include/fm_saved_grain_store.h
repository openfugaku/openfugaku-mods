#ifndef FM_SAVED_GRAIN_STORE_H
#define FM_SAVED_GRAIN_STORE_H

#include <stdbool.h>

/* by-profile, or in-use: the camera's own GRAIN EFFECT as the hand-over reads and sets it. `row` is a row of the
 * setting's conversion table (setp_conv_tables[XPP_SETP_GRAIN]). UI task. */
bool FM_SavedGrainStore_holds(unsigned int row);
/* A refused row is not reported: ask FM_SavedGrainStore_holds afterwards. */
void FM_SavedGrainStore_set(unsigned int row);

#endif
