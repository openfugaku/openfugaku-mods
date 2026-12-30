#ifndef FM_LIVE_FRAMES_H
#define FM_LIVE_FRAMES_H

#include <stdint.h>

/* The camera's live view as JPEG frames, encoded by the camera itself.
 *
 * One client. The camera makes one frame at a time: it is lent to the client
 * as `count` memory chunks, in order, and the next frame is made only after
 * FM_LiveFrames_release. Everything runs on the task the provider's replies
 * arrive on; on X-Processor 4 that is the USB task, and frames exist only
 * during a tether connection. */

/* A frame is ready. The chunk memory and both arrays are valid and unchanged
 * until FM_LiveFrames_release, which may be called from inside the call. */
typedef void (*FM_LiveFramesFrame)(const uint8_t *const *chunk, const uint32_t *bytes, uint32_t count);

/* Start live frames at this size, or start again at another size when they
 * already run: frames follow through `frame` until FM_LiveFrames_stop. A
 * frame the client still holds becomes void. A size the camera does not have
 * starts nothing. */
void FM_LiveFrames_start(uint32_t width, uint32_t height, FM_LiveFramesFrame frame);

/* No more frames: live view is stopped and, where starting it needed the
 * host to take control of the camera, control is given back. A frame the
 * client still holds becomes void. */
void FM_LiveFrames_stop(void);

/* The client is done with the frame it was lent. */
void FM_LiveFrames_release(void);

/* Whatever carried the requests is gone (a cable was pulled): forget every
 * open request. Nothing is asked of the camera. */
void FM_LiveFrames_reset(void);

/* 1 when live frames are neither running nor being started or stopped. */
int FM_LiveFrames_idle(void);

#endif
