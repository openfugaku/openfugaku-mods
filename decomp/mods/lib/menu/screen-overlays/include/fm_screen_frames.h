#ifndef FM_SCREEN_FRAMES_H
#define FM_SCREEN_FRAMES_H

/* Watches the passes that finish a stock frame (X-Processor Pro and X-Processor 4; the X70's compositor has
 * x70_compositor_observe_frame_complete). The observer runs in every pass, whatever is visible: with 0 before the
 * first painter and with 1 after the last, when the frame is what stock presents. On X-Processor 4 it reads the frame
 * with x70_osd_frame_* inside the call. It runs on stock's graphics task and must return at once: it may note the
 * frame or start a timer, never wait. One observer; returns 0, or -28 when another one is registered. */
int FM_ScreenFrames_observe(void (*observer)(int finished));

#endif
