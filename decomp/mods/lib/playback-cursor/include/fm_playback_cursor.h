#ifndef FM_PLAYBACK_CURSOR_H
#define FM_PLAYBACK_CURSOR_H

#include <stdint.h>

struct FM_PlaybackCursor {
    uint32_t count;  /* photos on the SD card */
    uint32_t index;  /* position of the selected photo */
    uint16_t folder; /* DCF folder number of the selected photo */
    uint16_t file;   /* DCF file number of the selected photo */
};

/* Read the SD card's cursor. Returns 1 and fills `out` when the camera holds a
 * consistent selection, else 0. */
int FM_PlaybackCursor_read(struct FM_PlaybackCursor *out);

/* Copy the selected DCF path, including its terminator. Returns zero
 * if the camera changes the selection during the copy. */
enum { FM_PLAYBACK_PATH_SIZE = 30 };
int FM_PlaybackCursor_path(char out[FM_PLAYBACK_PATH_SIZE]);

#endif
