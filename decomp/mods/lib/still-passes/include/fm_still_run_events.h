#ifndef FM_STILL_RUN_EVENTS_H
#define FM_STILL_RUN_EVENTS_H

#include <stdbool.h>
#include <stdint.h>
#include "fm_event.h"
#include "fm_still_passes.h"
#include "fm_still_source.h"

/* A shot's main still reached its encode (EXR II, X-Processor Pro and 4).
 * Delivered once for each, in burst drive too, on the capture task inside the
 * shot window, before any pass is asked and whether or not one runs. A handler
 * must not block. A RAW CONVERSION is not one, nor is the second encode of the
 * same picture. `pixels` is the first row of the window the encode reads (YUV
 * 4:2:2), which a handler may read and write until it returns; NULL when the
 * picture cannot be reached from here, as on EXR II. */
struct FM_StillReached {
    const void *request;    /* names the still */
    void *pixels;
    uint32_t width;         /* pixels */
    uint32_t stride;        /* bytes from a row to the next */
    uint32_t height;
};
FM_EVENT(FM_StillReached, FM_EVENT_TASK, "capture task locks", 0, 0);
/* From a handler of FM_StillReached, on a body whose passes lease their memory (still-passes/xpp/leased): this still
 * will not be saved, so no pass draws over it. Other handlers still see it. keepFrame takes that back. */
void FM_XppStill_dropFrame(void);
void FM_XppStill_keepFrame(void);

/* An encode begins that is no main still's: a shot's thumbnail or preview among
 * others, before stock reads its plane (still-passes/xpp/held). Delivered on
 * the capture task. A handler must not block, and may read and write the plane
 * until it returns; pixels is NULL when it cannot be reached from here. */
struct FM_StillSmallReached {
    FM_StillPlaneWindow plane;
    void *pixels;           /* the plane's first byte */
};
FM_EVENT(FM_StillSmallReached, FM_EVENT_TASK, "capture task locks", 0, 0);

/* The developed picture has been selected. Capture-scoped settings are
 * installed here, before the chain takes its immutable shot snapshot. */
struct FM_StillRunStarting {
    const void *pixels;   /* the raster's first row: names it, not for reading */
    uint32_t width;       /* pixels */
    bool encoded_again;   /* FM_StillShot.encoded_again */
};
FM_EVENT(FM_StillRunStarting, FM_EVENT_TASK, "capture task locks", 0, 0);

/* Delivered on the capture task after all passes return and the running
 * flag clears, before stock compression resumes. */
struct FM_StillRunFinished {
    const void *pixels;
    unsigned int run;
    bool encoded_again;
    bool completed;
    bool burst;      /* a frame shot in continuous drive (never a RAW CONVERSION) */
};
FM_EVENT(FM_StillRunFinished, FM_EVENT_TASK, "emitter locks", 0, 0);

/* Asked before FM_StillRunStarting and before any pass latches: whoever keeps
 * the record of the picture's development fills in the shot's film,
 * development, output_space and encoding. What it points them at stays valid
 * until the run has finished. `stage` names the stock development, NULL for
 * the one whose metadata was just written. */
struct FM_StillDevelopmentAsked { const void *stage; FM_StillShot *shot; };
FM_EVENT(FM_StillDevelopmentAsked, FM_EVENT_TASK, "capture task locks", 0, 0);

/* The part of a whole width x height 3:2 plane that the JPEG after this RAW
 * preview saves, asked of whatever crops it. A handler that knows it writes
 * `saved` and sets answered. */
struct FM_StillPictureWindowAsked {
    uint32_t width, height;
    FM_StillRect *saved;
    bool *answered;
};
FM_EVENT(FM_StillPictureWindowAsked, FM_EVENT_TASK, "capture task locks", 0, 0);

/* The part of a developed window that will be saved, asked of whatever crops
 * it. A handler that does writes `saved`, relative to the window, and sets
 * answered; one that keeps a teleconverter's crop at its own size rather than
 * scaling it up sets native_size. */
struct FM_StillSavedWindowAsked {
    uint32_t x, y, width, height;
    FM_StillRect *saved;
    bool *answered, *native_size;
};
FM_EVENT(FM_StillSavedWindowAsked, FM_EVENT_TASK, "capture task locks", 0, 0);

/* Where the photograph lies in the plane an encode reads at `source`, asked of whatever composes a canvas around it
 * before the passes run. A handler that made that canvas writes `picture` (pitch in bytes) and sets answered. */
struct FM_StillComposedPicture { void *pixels; uint32_t width, height, pitch; };
struct FM_StillComposedAsked {
    const void *source;
    struct FM_StillComposedPicture *picture;
    bool *answered;
};
FM_EVENT(FM_StillComposedAsked, FM_EVENT_TASK, "compression task", 0, 0);

/* The proportion a RAW conversion in playback saves its picture in, asked as
 * one of its JPEGs is encoded. A handler that is converting writes the ratio
 * and sets answered; it crops the main picture itself. */
struct FM_StillConversionAspectAsked { uint16_t *width, *height; bool *answered; };
FM_EVENT(FM_StillConversionAspectAsked, FM_EVENT_TASK, "compression task", 0, 0);

/* A picture developed ahead of its encode reached the primary encode: once for
 * each pass that raised its size, named by its look order. */
struct FM_StillEncodeReached { const void *request; uint32_t order; };
FM_EVENT(FM_StillEncodeReached, FM_EVENT_TASK, "capture task locks", 0, 0);

/* Where a run on EXR II stands, in builds with FM_CAPTURE_PROGRESS only. `phase` is an FM_CapturePhase of the pass at
 * look order `order`, or with order 0 an FM_CaptureBoundary of the run (fm_capture_progress.h). A handler must not block. */
struct FM_StillProgressed { uint32_t order, phase, value; };
FM_EVENT(FM_StillProgressed, FM_EVENT_TASK, "capture task locks", 0, 0);

#endif
