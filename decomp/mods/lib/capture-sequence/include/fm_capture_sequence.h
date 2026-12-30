#ifndef FM_CAPTURE_SEQUENCE_H
#define FM_CAPTURE_SEQUENCE_H

#include "fm_event.h"

#include <stdbool.h>

/* The shutter fired in STILL IMAGE drive: once per picture, while the camera
 * is in REC, and for each frame of a burst that becomes one picture
 * (fm_burst_average.h). The exposure may still be running, and a quick
 * picture's file may already be saved. Delivered on the UI task. A handler that
 * wants more pictures starts a series here (below). */
FM_NOTICE_EVENT(FM_PictureExposed, FM_EVENT_TASK, "UI task", FM_EVENT_MAY_SCHEDULE, 0);

/* A picture's last file is saved: once per file number, so FINE+RAW is one.
 * Only for a picture the camera takes: never for a file a mod saves or one
 * written over USB. Delivered on the storage task. */
FM_NOTICE_EVENT(FM_PictureSaved, FM_EVENT_TASK, "storage task", FM_EVENT_MAY_SCHEDULE, 0);

/* A sequence of two or more pictures from one press has ended: its pictures
 * are the last `shots` file numbers. Delivered on the UI task, once the last
 * picture is saved. */
enum FM_PictureSeriesEnd {
    FM_PictureSeriesEnd_COMPLETE,     /* every planned picture was taken */
    FM_PictureSeriesEnd_LIMIT,        /* what the series changes can go no further */
    FM_PictureSeriesEnd_INTERRUPTED,  /* the camera stopped it */
    /* The photographer turned to something else: a menu, playback, a movie,
     * another drive mode, POWER. Told to the series' own `ended`, never
     * announced: a reader that shows the result would take the camera away
     * from them. */
    FM_PictureSeriesEnd_ABANDONED,
};
struct FM_PictureSeriesEnded { unsigned int shots; unsigned int reason; };
FM_EVENT(FM_PictureSeriesEnded, FM_EVENT_TASK, "UI task", 0, 0);

/* A reader of FM_PictureSeriesEnded that puts the series' result on the screen
 * (a stack in playback) says so while it handles the event; the series' owner
 * takes the answer once the event has returned. Taking clears it. */
void FM_CaptureSequence_showResult(void);
bool FM_CaptureSequence_takeResultShown(void);

/* Whether one press takes one picture (STILL IMAGE drive). */
bool FM_CaptureSequence_isSingleFrame(void);

/* A series: a feature's pictures, one after another, from the photographer's
 * one press. This library takes them. It waits for each picture as long as
 * the camera needs, whatever the shutter time; it ends the series when the
 * camera does not take a picture or cannot save it, and when the photographer
 * turns to something else. The feature only says what comes between them. */
enum FM_CaptureSeriesStep {
    FM_CaptureSeriesStep_WAIT,  /* ask again */
    FM_CaptureSeriesStep_TAKE,  /* take the next picture */
    FM_CaptureSeriesStep_END,   /* FM_CaptureSeries_end: the series is over */
};
static inline int FM_CaptureSeries_end(enum FM_PictureSeriesEnd reason)
{
    return FM_CaptureSeriesStep_END + (int)reason;
}
struct FM_CaptureSeries {
    /* Picture `number` of the series is being exposed. 1 is the one that
     * started it. */
    void (*exposed)(unsigned int number);
    /* `taken` pictures are saved and the camera is at rest, so it takes a lens
     * move or a picture now: the FM_CaptureSeriesStep to take, or
     * FM_CaptureSeries_end. Asked about every 20 ms while it answers WAIT and
     * the camera is at rest. `waited` is the ms since the first time it was
     * asked for this picture, and 0 only then. */
    int (*next)(unsigned int taken, unsigned int waited);
    /* The series is over, before FM_PictureSeriesEnded. */
    void (*ended)(enum FM_PictureSeriesEnd reason);
};

/* While FM_PictureExposed is handled: the picture is the first of `series`,
 * whose functions are called on the UI task. False when another series runs. */
bool FM_CaptureSequence_startSeries(const struct FM_CaptureSeries *series);

#endif
