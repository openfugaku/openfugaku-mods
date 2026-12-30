#ifndef FM_PLAYBACK_ASSIGNMENTS_H
#define FM_PLAYBACK_ASSIGNMENTS_H

#include <stdbool.h>
#include <stdint.h>

enum {
    FM_PLAYBACK_SELECT_TRANSFER = 0,
    FM_PLAYBACK_TRANSFER = 4,
    FM_PLAYBACK_FRAME_IO = 5,
    FM_PLAYBACK_TRIMMING = 8,
    FM_PLAYBACK_ROTATE = 9,
    FM_PLAYBACK_LINK = 10,
    FM_PLAYBACK_UNASSIGNED = UINT8_MAX,
    FM_PLAYBACK_SETTING = 3603,
};

bool FM_PlaybackButtons_stockKey(unsigned int key);
bool FM_PlaybackButtons_customKey(unsigned int key);

#endif
