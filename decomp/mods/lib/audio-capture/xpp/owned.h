#ifndef AUDIO_CAPTURE_XPP_OWNED_H
#define AUDIO_CAPTURE_XPP_OWNED_H

#include <stdint.h>

#define FM_CAPTURE_CHUNK_FRAMES 2400u
#define FM_CAPTURE_BUFFER_COUNT 6u

int FM_capture_owned_active(void);
int FM_capture_owned_start(void);
unsigned FM_capture_owned_next(int16_t *staging);
int FM_capture_owned_stop(void);

#endif
