#include "fm_playback_assignments.h"

bool FM_PlaybackButtons_stockKey(unsigned int key)
{
    return key == FM_PLAYBACK_SELECT_TRANSFER || key == FM_PLAYBACK_TRANSFER ||
           key == FM_PLAYBACK_FRAME_IO;
}

bool FM_PlaybackButtons_customKey(unsigned int key)
{
    return key >= FM_PLAYBACK_TRIMMING && key <= FM_PLAYBACK_LINK;
}
