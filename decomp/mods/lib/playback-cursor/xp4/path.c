#include "../include/fm_playback_cursor.h"

/* PLAYCONT 042a1da0 copies the selected path to the playback record +0x14.
 * 02013cac saves this same field as UI_SETP_LAST_READ_FULLPATH. */
extern volatile char playback_current_path[];

int FM_PlaybackCursor_path(char out[FM_PLAYBACK_PATH_SIZE])
{
    for (unsigned i = 0; i < FM_PLAYBACK_PATH_SIZE; ++i) out[i] = playback_current_path[i];
    if (out[FM_PLAYBACK_PATH_SIZE - 1]) return 0;
    for (unsigned i = 0; i < FM_PLAYBACK_PATH_SIZE; ++i)
        if (playback_current_path[i] != out[i]) return 0;
    return 1;
}
