#ifndef FM_FRAME_PREVIEW_H
#define FM_FRAME_PREVIEW_H

#include <stdint.h>

/* A completed-frame Movie preview on the rear LCD: while F-Log2 Movie is on
 * the rear LCD and the feature wants it, each new completed live picture is
 * rendered into one of two private frames on worker threads, and the LCD is
 * handed the newest finished frame in place of stock's. The body's
 * implementation leases the memory, runs the threads, starts and drains on
 * the UI task and gives everything back when the feature lets go or the
 * loader retreats. Its counters are FM_FramePreview_* words.
 *
 * The feature supplies only what a frame looks like (render) and whether it
 * wants the preview now (wanted). */

/* Render `rows` lines of `width` 4:2:2 pixels (Y0 Y1 Cb Cr per pair) from
 * source to destination; both have `pitch` bytes per line. source,
 * destination and pitch are multiples of 16. Runs on several worker threads
 * at once, each on its own band of lines; it must not block. */
typedef void (*FM_FramePreviewRender)(const uint8_t *source, uint8_t *destination,
                                      unsigned width, unsigned rows, unsigned pitch);
/* Nonzero while the feature wants the preview. Read on the UI task, in the
 * LCD's picture load and on the workers: it must not block. */
typedef int (*FM_FramePreviewWanted)(void);

/* Attach once, before the preview may start (FM_BootBackground). */
void FM_FramePreview_attach(FM_FramePreviewRender render, FM_FramePreviewWanted wanted);

#endif
