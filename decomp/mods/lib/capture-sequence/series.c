/* The camera's pictures, their events and the one running series.
 *
 * The camera's own tasks only count: a picture begun, a picture saved.
 * Everything else happens in look(), on the UI task, so a series and the
 * feature that owns it share no state with another task. look() runs after
 * each picture is begun, after the camera has left REC and, while a series
 * runs, every LOOK_MS.
 *
 * Nothing here has a time limit. A long exposure, its dark frame, a
 * self-timer, a slow SD card and an image review all keep the camera from
 * being at rest, and only a camera at rest is asked what became of its last
 * picture: it was taken or not, saved or not. */
#include "fm_camera_state.h"
#include "fm_event.h"
#include "fm_work.h"
#include "include/target/fm_capture_sequence_provider.h"
#include "x70_timer_clock.h"

#define LOOK_MS 20      /* how often a running series looks at the camera */
#define PRESS_MS 100    /* a full press held, as stock `key S2 ONOFF` */

FM_NOTICE_EVENT_DEFINE(FM_PictureSaved);
FM_NOTICE_EVENT_DEFINE(FM_PictureExposed);
FM_EVENT_DEFINE(FM_PictureSeriesEnded);

/* The camera's tasks: pictures begun, and the newest of them that is saved. */
static volatile unsigned int begun, saved;

/* UI task. */
static const struct FM_CaptureSeries *series;   /* the running one */
static unsigned int told;       /* pictures told as exposed, or passed over */
static unsigned int taken;      /* the running series' pictures */
static unsigned int since;      /* when the shutter was pressed or, while `asking`, when `next` was first asked */
static bool pressed;            /* the shutter is held down */
static bool owed;               /* a press has not brought its picture yet */
static bool asking;             /* `next` was asked what follows the last picture */
static bool away;               /* the camera has left REC since the last look */

static void look(void);
static void post_look(void);
FM_WORK_DEFINE(look_work, post_look, FM_PHASE_OVERLAYS);
static void post_look(void)
{
    if (FM_CaptureSequenceProvider_post(look)) (void)FM_Work_scheduleAfter(&look_work, LOOK_MS);
}

void FM_CaptureSequence_exposed(void)
{
    if (!FM_CaptureSequence_isSingleFrame()) return;
    (void)__sync_fetch_and_add(&begun, 1u);
    (void)FM_Work_schedule(&look_work);
}

void FM_CaptureSequence_saved(void)
{
    saved = begun;
    FM_PictureSaved_emit();
}

/* Inside stock's change of mode, so only note it. The timers stand still while
 * the camera sleeps: the look may come after the wake, back in REC. */
static void camera_state_changed(void)
{
    if (FM_CameraState_mode() == FM_CAMERA_STATE_REC) return;
    away = true;
    (void)FM_Work_schedule(&look_work);
}
FM_ON(FM_CameraStateChanged, camera_state_changed);

static void let_go(void)
{
    if (!pressed) return;
    pressed = false;
    FM_CaptureSequenceProvider_release();
}

static void end(enum FM_PictureSeriesEnd reason)
{
    const struct FM_CaptureSeries *ended = series;
    /* A series goes on from a saved picture only, so just the last can lack its file. */
    const struct FM_PictureSeriesEnded event = {.shots = taken - (saved != begun), .reason = reason};
    let_go();
    series = 0;
    ended->ended(reason);
    if (event.shots >= 2 && reason != FM_PictureSeriesEnd_ABANDONED) FM_PictureSeriesEnded_emit(&event);
}

bool FM_CaptureSequence_startSeries(const struct FM_CaptureSeries *started)
{
    if (series) return false;
    series = started;
    taken = 1;
    owed = asking = false;
    series->exposed(taken);
    return true;
}

static void tell_exposures(void)
{
    while (told != begun) {
        ++told;
        if (series) {
            owed = asking = false;
            series->exposed(++taken);
        }
        FM_PictureExposed_emit();
    }
}

/* The camera is at rest: a press has brought its picture by now or never will,
 * and the last picture is saved or never will be. */
static void go_on(unsigned int now)
{
    unsigned int waited = 0;
    int step;
    if (owed || saved != begun) {
        end(FM_PictureSeriesEnd_INTERRUPTED);
        return;
    }
    if (asking) waited = now != since ? now - since : 1;
    else since = now;
    asking = true;
    step = series->next(taken, waited);
    if (step >= FM_CaptureSeriesStep_END) {
        end((enum FM_PictureSeriesEnd)(step - FM_CaptureSeriesStep_END));
    } else if (step == FM_CaptureSeriesStep_TAKE) {
        since = now;
        pressed = owed = true;
        (void)FM_CaptureSequenceProvider_press();   /* refused, it brings no picture: seen once the camera is at rest */
    }
}

static void look(void)
{
    /* Read before the counts: what is over by now is in them. */
    const bool rest = FM_CaptureSequenceProvider_atRest();
    const bool left = away || FM_CameraState_mode() != FM_CAMERA_STATE_REC;
    const unsigned int now = FM_TimerClock_milliseconds();

    away = false;
    if (left) told = begun;     /* pictures from before the photographer went elsewhere start nothing */
    tell_exposures();
    if (!series) return;
    if (left || !FM_CaptureSequence_isSingleFrame() || !FM_CaptureSequenceProvider_shootingDisplay()) {
        end(FM_PictureSeriesEnd_ABANDONED);
        return;
    }
    if (pressed) {
        if (now - since >= PRESS_MS) let_go();  /* the camera has taken that in by the next look */
    } else if (rest) {
        go_on(now);
    }
    if (series && FM_Work_scheduleAfter(&look_work, LOOK_MS) < 0) end(FM_PictureSeriesEnd_ABANDONED);
}

static bool result_shown;
void FM_CaptureSequence_showResult(void) { result_shown = true; }
bool FM_CaptureSequence_takeResultShown(void)
{
    const bool shown = result_shown;
    result_shown = false;
    return shown;
}
