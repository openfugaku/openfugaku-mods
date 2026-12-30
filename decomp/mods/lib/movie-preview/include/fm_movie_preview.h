#ifndef FM_MOVIE_PREVIEW_H
#define FM_MOVIE_PREVIEW_H

#include <stdint.h>

/* A completed-frame Movie preview (False Color) needs two moments of stock's:
 *
 * - the rear LCD's picture load: given the picture stock is about to hand the
 *   LCD, return the picture to hand it instead (stock's own to keep it). It
 *   runs inside stock's display commit, so it must not block.
 * - a tick on the UI task, before the task waits for its next message, where
 *   the feature takes its start and stop decisions.
 *
 * The body's implementation places both; until FM_MoviePreview_attach is
 * called, stock runs as without the library. */
typedef uint32_t (*FM_MoviePreviewPicture)(uint32_t stock_picture);
typedef void (*FM_MoviePreviewTick)(void);

/* Attach once, before the preview may start. Either may be 0. */
void FM_MoviePreview_attach(FM_MoviePreviewPicture picture, FM_MoviePreviewTick tick);

#endif
