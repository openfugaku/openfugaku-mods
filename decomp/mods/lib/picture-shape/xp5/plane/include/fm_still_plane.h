#ifndef FM_STILL_XP5_PLANE_H
#define FM_STILL_XP5_PLANE_H

#include "../../../include/fm_still_frame.h"

/* The selectors and descriptor of one stock encoder call. Either may be NULL. */
FM_StillXP5Frame FM_StillXP5Decode(const uint8_t *params, const uint8_t *descriptor);

#endif
