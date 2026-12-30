#ifndef FM_STILL_CAPTURE_H
#define FM_STILL_CAPTURE_H

struct x70_still_plane;
struct metadata_request;
struct metadata_async_event;
#include <target/fm_picture_metadata_port.h>
#include "fm_warp_window.h"

/* The EXR II image warp's reads around its linear samples (fm_warp_window.h):
 * - with lens correction, one cell of the radial grid it interpolates, at most
 *   64 destination pixels (image_choose_supplied_radial_grid), in source pixels;
 * - the resampling filter and the derivatives made from the plane after the
 *   passes (thumbnail and preview planes), 32 pixels of the decimated source. */
#define STILL_WARP_GRID 64u
#define STILL_WARP_REACH(scale, shift) ((((STILL_WARP_GRID * (scale) + 4095u) >> 12) << (shift)) + 1u)
#define STILL_WARP_FOOTPRINT 32u

/* Sets the plane's kept pixels (FM_StillDescription.kept) to the spans read, with the window inside them. */
void FM_StillKeep(struct x70_still_plane *plane, struct FM_warp_span x, struct FM_warp_span y);
/* Every pixel of the plane is read. */
void FM_StillKeepWhole(struct x70_still_plane *plane);

/* Not weak: a body that cannot drop a still must not build (exr2/reject.c). */
void FM_StillRejectEncode(struct metadata_async_event *);
int FM_StillApplyBeforeResize(const struct x70_still_plane *plane);
/* The receipt of the early run behind the picture being encoded, 0 without one
 * (capture/ sets it; X70_SHARED). */
extern volatile unsigned int FM_StillCaptureEncodingFlags;

#if FM_PICTURE_METADATA_NATIVE
struct FM_PictureValues;
void FM_StillSnapshotConversion(struct FM_PictureValues *metadata);
void FM_StillCaptureStartConversion(void);
bool FM_StillCaptureIsConversion(const struct metadata_request *request);
void FM_StillCaptureFinishConversion(const struct metadata_request *request);
#endif

#endif
