#ifndef XPP_AUDIO_CAPTURE_H
#define XPP_AUDIO_CAPTURE_H

#include <stdint.h>

/* Stock UI task only. Capture owns the input in stills REC and SET-UP from
 * REC, or observes an already-running MOV standby stream. Return a negative
 * value when capture is unavailable. Stock transitions or playback can end
 * an owned stream. Stop before asking to start a new session. */
int xpp_audio_capture_start(void);

/* 1 returns a fresh block of interleaved S16LE samples at 48 kHz. The
 * frame count may vary. The staging block is valid until the next call
 * or stop. 0 returns no block. Call regularly while listening, and stop
 * on page exit. */
int xpp_audio_capture_next(const int16_t **stereo, unsigned *frames);

/* End capture on the stock UI task. Safe to repeat. The owned stream drains
 * before releasing DMA storage. A failed drain keeps its storage pinned. */
void xpp_audio_capture_stop(void);

#endif
