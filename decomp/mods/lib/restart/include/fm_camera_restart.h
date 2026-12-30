/* Restart without the operating system, or park until a power cycle when
 * the processor has no freestanding restart. Neither path returns. */
#ifndef FM_CAMERA_RESTART_H
#define FM_CAMERA_RESTART_H

__attribute__((noreturn)) void fm_camera_restart(void);

/* Restart a camera whose stock firmware is running (X-Processor 5): ask stock's
 * power-off for a wake alarm, so the camera powers off and cold boots again
 * about a second later. Stock reads `wake_seconds` as a time of its clock, long
 * past for every value allowed here, and then arms its shortest alarm. Unlike fm_camera_restart this needs the operating
 * system, and it returns: the power-off completes on stock's own tasks, so the
 * caller keeps running until it does.
 *
 * Stock commits no settings on this path (its POWER shutdown does), so
 * the library calls the flush registered with FM_CameraRestart_setFlush first
 * and requests the restart only when it returns 0. Nothing blocks: while the
 * flush is still writing, call again from a later event. */
enum {
    FM_CAMERA_RESTART_REQUESTED = 0,
    FM_CAMERA_RESTART_BAD_WAKE = -1,
    FM_CAMERA_RESTART_FLUSH_FAILED = -2,
    FM_CAMERA_RESTART_BUSY = -3,
    FM_CAMERA_RESTART_FLUSH_PENDING = -4
};

/* A flush returns 0 when everything it owns is written, a positive value while
 * writes are still in progress and a negative value when one failed. */
typedef int (*FM_CameraRestartFlush)(void);

/* Registers the settings flush (null removes it). One flush; the owner of the
 * settings store registers it (xp5/settings-flush does so for lib/settings). Returns
 * the previous one. */
FM_CameraRestartFlush FM_CameraRestart_setFlush(FM_CameraRestartFlush flush);

/* wake_seconds is 1 to 255. A second request while one is pending returns
 * FM_CAMERA_RESTART_BUSY and sends nothing. */
int FM_CameraRestart_request(unsigned int wake_seconds);

/* Restart now from a camera whose core 0 is dead (X-Processor 5). Stock's task
 * for FM_CameraRestart_request's power-off runs on core 0; this runs the same
 * power-off on the calling task. The camera cold boots about a second later.
 *
 * Unsaved settings are lost: the registered flush is not called, because its
 * SD card write needs core 0 too, and stock's settings commit does not run. A
 * file open on an SD card is cut off as if the battery were pulled. The
 * restart itself writes no camera flash.
 *
 * Call it on a stock task off core 0, such as FM_TimerGuard's `stuck`, and only
 * when core 0 will not run again. It does not return. It waits for the power
 * controller's locks: if a thread on core 0 died or was left holding one, the
 * camera stays on and needs a battery pull. */
void FM_CameraRestart_withoutFlush(void);

#endif
