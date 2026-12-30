#ifndef FM_LIVE_FRAMES_PROVIDER_H
#define FM_LIVE_FRAMES_PROVIDER_H

#include <stdint.h>

/* What live_frames.c asks of a camera, and what the camera tells it. A header
 * for lib/live-frames' providers; a client uses fm_live_frames.h.
 *
 * Every request below is answered exactly once, later and on the same task,
 * and live_frames.c makes one request at a time. FM_LiveFramesProvider_awaitReady
 * is no request: nothing is asked of the camera. */

/* Choose the frame size. 0: the camera has no such size and no request was
 * made. Otherwise answered with FM_LiveFrames_providerDone. */
int FM_LiveFramesProvider_size(uint32_t width, uint32_t height);
/* Start live view. Answered with FM_LiveFrames_providerDone: 0 started,
 * anything else refused. */
void FM_LiveFramesProvider_start(void);
/* Stop live view. Answered with FM_LiveFrames_providerDone. */
void FM_LiveFramesProvider_stop(void);
/* Take control of the camera for the host (1) or give it back to the camera
 * (0). Answered with FM_LiveFrames_providerDone. */
void FM_LiveFramesProvider_control(int host);
/* Ask for the announced frame's memory. Answered with
 * FM_LiveFrames_providerFrame. */
void FM_LiveFramesProvider_fetch(void);
/* Give the announced frame back, so the camera makes the next one. Answered
 * with FM_LiveFrames_providerDone. */
void FM_LiveFramesProvider_discard(void);
/* The camera refused because it is busy: say when it is worth asking again,
 * with FM_LiveFrames_providerReady on the same task, 1 when what kept the camera
 * busy is over, 0 when that takes longer than a start should wait. Nothing
 * waits meanwhile. 0: cannot be told, and nothing follows.
 *
 * FM_LiveFrames_providerRefused is 0 once nobody wants to know any more; it may be
 * called on any task. */
int FM_LiveFramesProvider_awaitReady(void);

/* Whether an announcement is wanted now: the provider keeps the frame's
 * identity only then. */
int FM_LiveFrames_providerExpecting(void);
/* The camera has a frame ready. */
void FM_LiveFrames_providerAnnounced(void);
void FM_LiveFrames_providerDone(uint32_t result);
int FM_LiveFrames_providerRefused(void);
void FM_LiveFrames_providerReady(int ready);
/* `ok` 0: the camera could not give the frame's memory. */
void FM_LiveFrames_providerFrame(const uint8_t *const *chunk, const uint32_t *bytes, uint32_t count, int ok);

#endif
