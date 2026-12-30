/* The real series.c, work scheduler and events on a fake camera, driven by a
 * series that takes FRAMES pictures INTERVAL apart. One scenario per run. */
#include "fake_camera.h"
#include "fm_camera_state.h"

#include <string.h>

enum { FRAMES = 3 };
static unsigned int interval;
static struct {
    unsigned int exposed, asked, first_asks, ends, last_taken, last_waited;
    enum FM_PictureSeriesEnd reason;
} seen;

static void exposed(unsigned int number) { CHECK(number == ++seen.exposed); }
static int next(unsigned int taken, unsigned int waited)
{
    /* Asked with the camera at rest and every picture saved; 0 ms the first time only. */
    CHECK(FM_CaptureSequenceProvider_atRest() && taken == seen.exposed && camera.files == camera.pictures);
    CHECK(taken == seen.last_taken ? waited > seen.last_waited : !waited);
    if (taken != seen.last_taken) ++seen.first_asks;
    seen.last_taken = taken;
    seen.last_waited = waited;
    ++seen.asked;
    if (taken >= FRAMES) return FM_CaptureSeries_end(FM_PictureSeriesEnd_COMPLETE);
    return waited < interval ? FM_CaptureSeriesStep_WAIT : FM_CaptureSeriesStep_TAKE;
}
static struct FM_PictureSeriesEnded announced;
static unsigned int announcements;
static void ended(enum FM_PictureSeriesEnd reason)
{
    CHECK(!announcements);
    ++seen.ends;
    seen.reason = reason;
}
static const struct FM_CaptureSeries series = {.exposed = exposed, .next = next, .ended = ended};
static const struct FM_CaptureSeries other = {.exposed = exposed, .next = next, .ended = ended};

static unsigned int notices, saved_notices;
static bool wanted = true;
static void picture_exposed(void)
{
    ++notices;
    if (!wanted) return;
    CHECK(FM_CaptureSequence_startSeries(&series) == (seen.exposed == 1));
    CHECK(!FM_CaptureSequence_startSeries(&other));
}
FM_ON(FM_PictureExposed, picture_exposed);
static void picture_saved(void) { ++saved_notices; }
FM_ON(FM_PictureSaved, picture_saved);
static void series_ended(const struct FM_PictureSeriesEnded *event)
{
    announced = *event;
    ++announcements;
}
FM_ON(FM_PictureSeriesEnded, series_ended);

/* The series ended for `reason` after `pictures` pictures of the camera, and nothing follows by itself. */
static void over(enum FM_PictureSeriesEnd reason, unsigned int pictures)
{
    CHECK(seen.ends == 1 && seen.reason == reason && camera.pictures == pictures);
    camera_run(60000);
    CHECK(seen.ends == 1 && camera.pictures == pictures && camera.presses == camera.releases);
}
static void told_of(unsigned int shots)
{
    CHECK(announcements == (shots ? 1 : 0));
    CHECK(!shots || (announced.shots == shots && announced.reason == (unsigned int)seen.reason));
}

/* Every exposure takes 30 s, its dark frame as long: nothing is pressed or given up meanwhile. */
static void long_exposure(void)
{
    camera.exposure_ms = 60000;
    camera_shoot();
    camera_run(20);
    CHECK(seen.exposed == 1);
    camera_run(60000);
    CHECK(camera.pictures == 1 && !seen.asked);
    camera_run(200000);
    over(FM_PictureSeriesEnd_COMPLETE, FRAMES);
    told_of(FRAMES);
}
/* The UI task is late: the file is saved before it hears of the picture. */
static void file_before_notice(void)
{
    camera.ui_stalled = true;
    camera_shoot();
    camera_run(2000);
    CHECK(camera.files == 1 && !notices && saved_notices == 1);
    camera.ui_stalled = false;
    camera_run(10000);
    over(FM_PictureSeriesEnd_COMPLETE, FRAMES);
    told_of(FRAMES);
}
static void waits_the_interval(void)
{
    interval = 5000;
    camera_shoot();
    camera_run(1100);
    CHECK(seen.first_asks == 1);
    camera_run(4800);
    CHECK(camera.pictures == 1 && !camera.presses);
    camera_run(200);
    CHECK(camera.pictures == 2 && camera.shutter_down);
    camera_run(100);
    CHECK(!camera.shutter_down);
    camera_run(20000);
    over(FM_PictureSeriesEnd_COMPLETE, FRAMES);
    CHECK(seen.first_asks == FRAMES && camera.presses == FRAMES - 1);
}
static void self_timer(void)
{
    camera.timer_ms = 10000;
    camera_shoot();
    camera_run(9000);
    CHECK(!camera.pictures && !notices);
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, FRAMES);
    told_of(FRAMES);
}
static void timer_canceled(void)
{
    camera_shoot();
    camera.timer_ms = 10000;
    camera_run(5000);
    CHECK(camera.presses == 1 && camera.pictures == 1);
    camera_cancel_timer();
    camera_run(100);
    over(FM_PictureSeriesEnd_INTERRUPTED, 1);
    told_of(0);
}
static void press_refused(void)
{
    camera.press_refused = true;
    camera_shoot();
    camera_run(1300);
    over(FM_PictureSeriesEnd_INTERRUPTED, 1);
    CHECK(camera.presses == 1);
}
static void press_ignored(void)
{
    camera_shoot();
    while (camera.pictures < 2) camera_run(10);
    camera.press_ignored = true;
    camera_run(1300);
    over(FM_PictureSeriesEnd_INTERRUPTED, 2);
    CHECK(camera.presses == 2);
    told_of(2);
}
/* The third picture gets no file: the two before it are the series. */
static void file_lost(void)
{
    camera_shoot();
    while (camera.pictures < 3) camera_run(10);
    camera.no_file = true;
    camera_run(1300);
    over(FM_PictureSeriesEnd_INTERRUPTED, 3);
    told_of(2);
}
/* A lost file leaves nothing behind: the next press is a series of its own. */
static void after_a_lost_file(void)
{
    camera.no_file = true;
    camera_shoot();
    camera_run(1300);
    CHECK(seen.ends == 1 && seen.reason == FM_PictureSeriesEnd_INTERRUPTED && !announcements);
    memset(&seen, 0, sizeof seen);
    camera.no_file = false;
    camera.pictures = camera.files = 0;
    camera_shoot();
    camera_run(10000);
    over(FM_PictureSeriesEnd_COMPLETE, FRAMES);
    told_of(FRAMES);
}
static void menu_in_interval(void)
{
    interval = 5000;
    camera_shoot();
    camera_run(8000);
    CHECK(camera.pictures == 2 && camera.files == 2);
    camera.covered = true;
    camera_run(100);
    CHECK(seen.ends == 1);
    camera.covered = false;
    over(FM_PictureSeriesEnd_ABANDONED, 2);
    told_of(0);
}
static void left_rec(int mode)
{
    camera_shoot();
    camera_run(1500);
    CHECK(camera.pictures == 2 && camera.files == 1);
    camera_mode(mode);
    CHECK(!camera.shutter_down);
    camera_run(mode == FM_CAMERA_STATE_PLAYBACK ? 3000 : 0);
    camera_mode(FM_CAMERA_STATE_REC);
    camera_run(3000);
    over(FM_PictureSeriesEnd_ABANDONED, 2);
    told_of(0);
}
static void playback(void) { left_rec(FM_CAMERA_STATE_PLAYBACK); }
static void sleeps(void) { left_rec(FM_CAMERA_STATE_OTHER); }
/* POWER during the photographer's own picture: its series never starts, not even after the wake. */
static void sleeps_in_first_picture(void)
{
    camera.exposure_ms = 1000;
    camera.ui_stalled = true;
    camera_shoot();
    camera.ui_stalled = false;
    camera_sleep();
    camera_run(20000);
    CHECK(camera.pictures == 1 && !notices && !seen.exposed);
}
static void drive_changed(void)
{
    interval = 5000;
    camera_shoot();
    camera_run(2000);
    camera.drive_single = false;
    camera_run(100);
    camera.drive_single = true;
    over(FM_PictureSeriesEnd_ABANDONED, 1);
}
/* The photographer presses in the interval: it is the series' next picture. */
static void own_press(void)
{
    interval = 5000;
    camera_shoot();
    camera_run(2000);
    camera_shoot();
    camera_run(20);
    CHECK(seen.exposed == 2);
    camera_run(10000);
    over(FM_PictureSeriesEnd_COMPLETE, FRAMES);
    CHECK(camera.presses == 1);
}
/* A burst is told by its files only. */
static void burst(void)
{
    camera.drive_single = false;
    for (int i = 0; i < 3; ++i) {
        camera_shoot();
        camera_run(1500);
    }
    CHECK(camera.files == 3 && saved_notices == 3 && !notices && !seen.exposed);
    camera.drive_single = true;
    camera_shoot();
    camera_run(20);
    CHECK(notices == 1 && seen.exposed == 1);
    camera_run(20000);
    over(FM_PictureSeriesEnd_COMPLETE, 3 + FRAMES);
    told_of(FRAMES);
}
static void no_series(void)
{
    wanted = false;
    camera_shoot();
    camera_run(5000);
    CHECK(notices == 1 && saved_notices == 1 && camera.pictures == 1 && !seen.exposed && !announcements);
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } scenarios[] = {
        {"long-exposure", long_exposure}, {"file-before-notice", file_before_notice},
        {"interval", waits_the_interval}, {"self-timer", self_timer}, {"timer-canceled", timer_canceled},
        {"press-refused", press_refused}, {"press-ignored", press_ignored}, {"file-lost", file_lost},
        {"after-a-lost-file", after_a_lost_file}, {"menu-in-interval", menu_in_interval}, {"playback", playback},
        {"sleep", sleeps}, {"sleep-in-first-picture", sleeps_in_first_picture}, {"drive-changed", drive_changed},
        {"own-press", own_press}, {"burst", burst}, {"no-series", no_series},
    };
    camera_start();
    for (unsigned int i = 0; argc > 1 && i < sizeof scenarios / sizeof *scenarios; ++i)
        if (!strcmp(argv[1], scenarios[i].name)) return scenarios[i].run(), 0;
    printf("unknown scenario\n");
    return 2;
}
