/* The real FOCUS BKT, its shooting display and lib/capture-sequence's series
 * on a fake camera with a focus-by-wire lens: which frames a press takes and
 * where the lens stands for each, what the display shows, and what ends a
 * series. One scenario per run. */
#include <string.h>

#include "fake_camera.h"
#include "../focus_bkt.c"
#include "x70_screen_overlay.h"
#include "x70_text.h"

extern unsigned int fake_now;

/* ---- Lens: it stays where it is for less than an XF23mmF1.4 R moves ------ */
static struct {
    int position, infinity, off;    /* it lands `off` units beyond a target */
    bool manual, stuck, moving, unread;     /* unread: the lens answers without a position */
    int target;
    unsigned int arrives;
    int asked_least;                /* the shortest move asked for */
} lens = {.position = 500, .infinity = -9, .manual = true, .asked_least = 9999};
static bool lens_moving(void)
{
    if (lens.moving && (int)(fake_now - lens.arrives) >= 0) {
        lens.moving = false;
        lens.position = lens.target;
    }
    return lens.moving;
}
bool FM_Focus_isManual(void) { return lens.manual; }
bool FM_Focus_isMoving(void) { return lens_moving(); }
static int stands(void) { (void)lens_moving(); return lens.position; }
bool FM_Focus_position(int16_t *position)
{
    const int at = stands();
    return FM_Focus_reading(lens.unread ? INT16_MAX : at, position);
}
int16_t FM_Focus_infinity(void) { return (int16_t)lens.infinity; }
void FM_Focus_startMove(int16_t change)
{
    const int units = change < 0 ? -change : change;
    CHECK(!lens_moving() && !lens.unread);
    if (units < lens.asked_least) lens.asked_least = units;
    if (lens.stuck || units < 10) return;
    lens.target = lens.position + change + (change < 0 ? -lens.off : lens.off);
    lens.arrives = fake_now + 100 + (unsigned int)units * 4;
    lens.moving = true;
}
void FM_Focus_endMove(void) {}
static unsigned int f_number = 280;
unsigned int FM_Focus_fNumber(void) { return f_number; }
int FM_Focus_depthOfField(void) { return 0; }

/* ---- Display ------------------------------------------------------------- */
static void (*draw)(void);
static char title[32], plan_line[32];
int x70_screen_overlay_register(void (*drawn)(void)) { draw = drawn; return 0; }
int x70_text_guidance_title(const char *text) { strcpy(title, text); return 0; }
int x70_text_guidance(enum x70_text_guidance_key key, const char *label) { (void)key; (void)label; return 0; }
int x70_text_draw(int x, int y, const char *text, int color, int back, int alpha, enum x70_text_align align)
{
    (void)x; (void)y; (void)color; (void)back; (void)alpha; (void)align;
    if (!strncmp(text, "FRAMES", 6)) strcpy(plan_line, text);
    return 0;
}
static const char *shown(void) { title[0] = plan_line[0] = 0; draw(); return title; }
static int frames_shown(void)
{
    int frames = -1;
    (void)shown();
    (void)sscanf(plan_line, "FRAMES LEFT %d", &frames);
    return frames;
}

/* ---- The rest of the camera ---------------------------------------------- */
static int power_holds, power_takes;
int FM_PowerHold_take(void) { ++power_takes; ++power_holds; return 0; }
void FM_PowerHold_give(void) { CHECK(power_holds > 0); --power_holds; }
void FM_PowerHold_restart(void) {}
FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{
    FM_CameraStateSample now = {.valid = required};
    now.values.recIdle = FM_CaptureSequenceProvider_atRest();
    return now;
}
static unsigned int redraws;
int x70_menu_post(void (*work)(void)) { redraws += work == x70_menu_redraw; return FM_CaptureSequenceProvider_post(work); }
void x70_menu_redraw(void) { (void)shown(); }
int x70_menu_rec_without_active_menu(void) { return camera.mode == FM_CAMERA_STATE_REC && !camera.covered; }
int x70_menu_presenter_open(void) { return 0; }
struct x70_menu_item { int unused; };
const struct x70_menu_item focus_bkt_enabled_item;
static const struct FM_StillDriveMode *still_drive;
FM_NOTICE_EVENT_DEFINE(FM_StillDriveModesCollect);
int FM_StillDriveMode_register(const struct FM_StillDriveMode *offered) { still_drive = offered; return 0; }
int FM_StillDriveMode_enabled(const struct FM_StillDriveMode *offered, int saved) { (void)offered; return saved; }
int x70_settings_start(struct x70_settings_file *file, int ms) { (void)file; (void)ms; return 0; }
int x70_json_parse(struct x70_json *json, const char *text, int length, jsmntok_t *tokens, int count)
{ (void)json; (void)text; (void)length; (void)tokens; (void)count; return -1; }
static FM_InputKeyFilterFn key_filter;
int FM_Input_keyFilterRegister(FM_InputKeyFilterFn filter) { key_filter = filter; return 0; }
static void menu_ok(void)
{
    CHECK(key_filter(KEY_OK, 0, FM_INPUT_KEY_PRESS) == 1 && key_filter(KEY_OK, 0, FM_INPUT_KEY_RELEASE) == 1);
    camera_run(20);
}

/* ---- What happened ------------------------------------------------------- */
static int at[128];                 /* where the lens stood for each picture */
static unsigned int pictures;
static void note_picture(void) { at[pictures++] = stands(); }
FM_ON(FM_PictureExposed, note_picture);
static struct FM_PictureSeriesEnded announced;
static unsigned int announcements;
static void note_end(const struct FM_PictureSeriesEnded *event) { announced = *event; ++announcements; }
FM_ON(FM_PictureSeriesEnded, note_end);

/* The series is over with `frames` pictures; nothing follows, and the guide asks for START again. */
static void over(enum FM_PictureSeriesEnd reason, unsigned int frames)
{
    CHECK(!FM_focusBkt_taken && FM_focusBkt_stop == 1 + (int)reason);
    camera_run(60000);
    CHECK(camera.pictures == frames && pictures == frames && camera.presses == camera.releases);
    CHECK(announcements == (frames > 1 && reason != FM_PictureSeriesEnd_ABANDONED));
    CHECK(!announcements || (announced.shots == frames && announced.reason == (unsigned int)reason));
    CHECK(!power_holds && power_takes == 1);
    if (FocusBkt_active() && lens.manual && camera.mode == FM_CAMERA_STATE_REC)
        CHECK(FM_focusBkt_guide == 1 && !strcmp(shown(), "FOCUS NEAREST, PRESS MENU/OK"));
}
/* MANUAL with 3 FRAMES: the first is saved and the lens has moved on. */
static void first_frame(void)
{
    camera_shoot();
    camera_run(1500);
    CHECK(FM_focusBkt_taken == 1 && camera.files == 1 && at[0] != stands());
    CHECK(!strcmp(shown(), "FRAMES LEFT 2"));
}
/* The second frame too: enough for FOCUS STACKING. */
static void two_frames(void)
{
    FM_focusBkt_interval = 10;
    first_frame();
    camera_run(11500);
    CHECK(FM_focusBkt_taken == 2 && camera.files == 2 && camera.pictures == 2);
}
/* Evenly spaced from the first frame to `last`, no move below what a lens does. */
static void spaced(int last, unsigned int frames, int most)
{
    int least = 9999, widest = 0;
    CHECK(pictures == frames && at[frames - 1] == last);
    for (unsigned int i = 1; i < frames; ++i) {
        const int step = at[i] > at[i - 1] ? at[i] - at[i - 1] : at[i - 1] - at[i];
        if (step < least) least = step;
        if (step > widest) widest = step;
    }
    CHECK(frames < 2 || (least >= 10 && widest <= most && widest - least <= 1));
}

/* ---- Scenarios ----------------------------------------------------------- */
static void whole_series(void)
{
    FM_focusBkt_interval = 10;
    menu_ok();
    CHECK(frames_shown() == 3);
    redraws = 0;
    first_frame();
    CHECK(redraws == 2);            /* FRAMES LEFT, and the guide away */
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
    spaced(500 - 2 * 30, 3, 30);
    CHECK(FM_focusBkt_last_position == 470 && FM_focusBkt_last_move == -30);
}
static void long_exposure(void)
{
    camera.exposure_ms = 60000;     /* 30 s and as long a dark frame */
    camera_shoot();
    camera_run(400000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
}
/* IMAGE DISP. or a busy UI: a picture's file is numbered before FOCUS BKT hears of it. */
static void file_before_notice(void)
{
    camera.ui_stalled = true;
    camera_shoot();
    camera_run(900);
    CHECK(camera.files == 1 && !pictures);
    camera.ui_stalled = false;
    camera_run(20000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
}
static void self_timer(void)
{
    camera.timer_ms = 10000;
    camera_shoot();
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
}
static void focus_switched_before_file(void)
{
    camera_shoot();
    camera_run(100);
    CHECK(FM_focusBkt_taken == 1);
    lens.manual = false;
    camera_run(2000);
    over(FM_PictureSeriesEnd_INTERRUPTED, 1);
    lens.manual = true;
    CHECK(!strcmp(shown(), "FOCUS NEAREST, PRESS MENU/OK"));
}
static void drive_changed_before_file(void)
{
    camera_shoot();
    camera_run(100);
    camera.drive_single = false;
    camera_run(100);
    CHECK(!FM_focusBkt_taken && !strcmp(shown(), ""));
    camera.drive_single = true;
    still_drive->chosen();          /* FOCUS BKT is chosen again */
    camera_run(2000);
    over(FM_PictureSeriesEnd_ABANDONED, 1);
}
static void menu_in_interval(void)
{
    FM_focusBkt_interval = 10;
    first_frame();
    camera.covered = true;
    camera_run(100);
    CHECK(!FM_focusBkt_taken);
    camera_run(20000);
    camera.covered = false;
    over(FM_PictureSeriesEnd_ABANDONED, 1);
}
static void press_refused(void)
{
    camera.press_refused = true;
    camera_shoot();
    camera_run(3000);
    CHECK(camera.presses == 1);
    over(FM_PictureSeriesEnd_INTERRUPTED, 1);
}
static void file_lost(void)
{
    camera.no_file = true;
    camera_shoot();
    camera_run(3000);
    CHECK(!FM_focusBkt_taken && FM_focusBkt_stop == 1 + FM_PictureSeriesEnd_INTERRUPTED && camera.pictures == 1);
    camera.no_file = false;         /* the next press starts a series of its own */
    camera.pictures = camera.files = pictures = 0;
    power_takes = 0;
    camera_shoot();
    camera_run(20000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
}
static void lens_stuck(void)
{
    FM_focusBkt_interval = 2;
    first_frame();
    lens.stuck = true;
    camera_run(6000);
    over(FM_PictureSeriesEnd_LIMIT, 2);
}
static void sleep_in_interval(void)
{
    FM_focusBkt_interval = 10;
    first_frame();
    camera_sleep();
    camera_run(20000);
    over(FM_PictureSeriesEnd_ABANDONED, 1);
}
static void left_after_two(int mode)
{
    two_frames();
    camera_mode(mode);
    camera_mode(FM_CAMERA_STATE_REC);
    camera_run(100);
    over(FM_PictureSeriesEnd_ABANDONED, 2);
}
static void sleep_after_two_frames(void) { left_after_two(FM_CAMERA_STATE_OTHER); }
static void playback_after_two_frames(void) { left_after_two(FM_CAMERA_STATE_PLAYBACK); }
static void playback_in_interval(void)
{
    FM_focusBkt_interval = 10;
    first_frame();
    camera_mode(FM_CAMERA_STATE_PLAYBACK);
    camera_run(1000);
    camera_mode(FM_CAMERA_STATE_REC);
    camera_run(20000);
    over(FM_PictureSeriesEnd_ABANDONED, 1);
}
static void turned_off_after_two_frames(void)
{
    two_frames();
    *still_drive->enabled = 0;      /* by the drive list, in REC */
    still_drive->chosen();
    camera_run(100);
    over(FM_PictureSeriesEnd_ABANDONED, 2);
}
static void stock_drive_after_two_frames(void)
{
    two_frames();
    camera.drive_single = false;
    camera_run(100);
    over(FM_PictureSeriesEnd_ABANDONED, 2);
}
static void autofocus_after_two_frames(void)
{
    two_frames();
    lens.manual = false;
    camera_run(100);
    over(FM_PictureSeriesEnd_INTERRUPTED, 2);
}
static void sleep_in_first_exposure(void)
{
    camera.ui_stalled = true;
    camera_shoot();
    camera.ui_stalled = false;
    camera_sleep();
    camera_run(20000);
    CHECK(camera.pictures == 1 && !FM_focusBkt_taken && !power_takes);
}
static void sleep_before_first_file(void)
{
    camera_shoot();
    camera_run(100);
    CHECK(FM_focusBkt_taken == 1 && !camera.files);
    camera_sleep();
    camera_run(20000);
    over(FM_PictureSeriesEnd_ABANDONED, 1);
}
static void sleep_while_pressed(void)
{
    camera_shoot();
    while (!camera.shutter_down) camera_run(10);
    camera_sleep();
    camera_run(100);
    CHECK(!camera.shutter_down && !FM_focusBkt_taken && FM_focusBkt_stop == 1 + FM_PictureSeriesEnd_ABANDONED);
    camera_run(60000);              /* the picture that press took is a single one */
    CHECK(camera.presses == 1 && camera.pictures == 2 && camera.files == 2 && !FM_focusBkt_taken && !announcements);
}
/* AUTO: START, then END by MENU/OK; the ring is turned back before the press.
 * READY follows the lens, and the press takes what READY shows. */
static void ring_turned_at_ready(void)
{
    int planned;
    FM_focusBkt_mode = MODE_AUTO;
    lens.position = 800;
    menu_ok();
    lens.position = 300;
    menu_ok();
    CHECK(FM_focusBkt_guide == 3 && frames_shown() == 12);      /* 500 units, at most 49 apart */
    lens.position = 600;
    planned = frames_shown();
    CHECK(planned == 6);                                        /* 200 units */
    camera_shoot();
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, (unsigned int)planned);
    spaced(800, 6, 49);
}
/* Points or infinity nearer than the lens can move, and a little beyond that. */
static void near_points(void)
{
    for (int span = 0; span <= 25; ++span) {
        const int expected = span < 10 ? 1 : span < 20 ? 2 : span < 25 ? 3 : 0;
        for (int mode = MODE_MANUAL; mode <= MODE_AUTO; ++mode) {
            FM_focusBkt_mode = mode;
            FM_focusBkt_frames = 10;
            FM_focusBkt_step = 1;                               /* 10 units */
            f_number = 28;                                      /* so shallow that AUTO wants 10 too */
            lens.asked_least = 9999;
            lens.position = mode == MODE_AUTO ? 500 + span : -9 + span;
            menu_ok();
            if (mode == MODE_AUTO) { lens.position = 500; menu_ok(); }
            CHECK(FM_focusBkt_guide == 3);
            if (expected) CHECK(frames_shown() == expected);
            camera.pictures = camera.files = pictures = announcements = 0;
            power_takes = 0;
            const int planned = frames_shown();
            camera_shoot();
            camera_run(20000);
            over(FM_PictureSeriesEnd_COMPLETE, (unsigned int)planned);
            CHECK(planned == 1 || lens.asked_least >= 10);
            if (planned > 1) spaced(mode == MODE_AUTO ? 500 + span : -9, (unsigned int)planned, 19);
        }
    }
}
/* A lens that lands beyond each target still ends where the plan does. */
static void inexact_lens(void)
{
    lens.off = 3;
    FM_focusBkt_frames = 10;
    camera_shoot();
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, 10);
    for (int i = 1; i < 10; ++i) CHECK(at[i] == 500 - 30 * i - 3);
}
/* STEP 10 from 100: infinity comes first, so the frames spread evenly up to it. */
static void ends_at_infinity(void)
{
    lens.position = 91;
    FM_focusBkt_frames = 100;
    FM_focusBkt_step = 10;
    menu_ok();
    CHECK(frames_shown() == 3);
    camera_shoot();
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
    spaced(-9, 3, 55);
}

/* The lens answers without a position (32767): for a while the series waits, and nothing is planned from it. */
static void no_reading_at_first_exposure(void)
{
    lens.unread = true;
    camera_shoot();
    camera_run(1500);
    CHECK(FM_focusBkt_taken == 1 && camera.files == 1 && stands() == 500);
    lens.unread = false;
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
    spaced(500 - 2 * 30, 3, 30);
}
static void no_reading_between_frames(void)
{
    camera_shoot();
    camera_run(100);
    CHECK(FM_focusBkt_taken == 1 && !camera.files);
    lens.unread = true;
    camera_run(1500);
    CHECK(FM_focusBkt_taken == 1 && camera.files == 1 && stands() == 500);
    lens.unread = false;
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
    spaced(500 - 2 * 30, 3, 30);
}
/* Not a move seen: the next picture waits for where the lens has gone. */
static void no_reading_after_move(void)
{
    FM_focusBkt_interval = 1;
    camera_shoot();
    while (!lens.moving) camera_run(20);
    lens.unread = true;
    camera_run(1500);
    CHECK(FM_focusBkt_taken == 1 && camera.pictures == 1);
    lens.unread = false;
    camera_run(60000);
    over(FM_PictureSeriesEnd_COMPLETE, 3);
    spaced(500 - 2 * 30, 3, 30);
    CHECK(FM_focusBkt_last_move == -30);
}
static void reading_never_comes(void)
{
    lens.unread = true;
    camera_shoot();
    camera_run(6000);
    CHECK(stands() == 500);
    over(FM_PictureSeriesEnd_INTERRUPTED, 1);
}
static void reading_lost_for_good(void)
{
    FM_focusBkt_interval = 10;
    first_frame();
    lens.unread = true;
    camera_run(6000);
    over(FM_PictureSeriesEnd_INTERRUPTED, 1);
}
/* AUTO sets START, and READY tells FRAMES, from a real position only. */
static void no_reading_in_guide(void)
{
    FM_focusBkt_mode = MODE_AUTO;
    lens.position = 800;
    lens.unread = true;
    menu_ok();
    CHECK(FM_focusBkt_guide == 1 && !FM_focusBkt_startSet);
    lens.unread = false;
    menu_ok();
    CHECK(FM_focusBkt_guide == 2 && FM_focusBkt_start == 800);
    lens.position = 600;
    menu_ok();
    lens.unread = true;
    CHECK(frames_shown() == -1 && !strcmp(title, "READY, PRESS SHUTTER"));
    lens.unread = false;
    CHECK(frames_shown() == 6);
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } scenarios[] = {
        {"whole-series", whole_series}, {"long-exposure", long_exposure}, {"file-before-notice", file_before_notice},
        {"self-timer", self_timer}, {"focus-switched-before-file", focus_switched_before_file},
        {"drive-changed-before-file", drive_changed_before_file}, {"menu-in-interval", menu_in_interval},
        {"press-refused", press_refused}, {"file-lost", file_lost}, {"lens-stuck", lens_stuck},
        {"sleep-in-interval", sleep_in_interval}, {"sleep-after-two-frames", sleep_after_two_frames},
        {"playback-after-two-frames", playback_after_two_frames}, {"playback-in-interval", playback_in_interval},
        {"focus-bkt-turned-off-after-two-frames", turned_off_after_two_frames},
        {"stock-drive-after-two-frames", stock_drive_after_two_frames},
        {"autofocus-after-two-frames", autofocus_after_two_frames},
        {"sleep-in-first-exposure", sleep_in_first_exposure}, {"sleep-before-first-file", sleep_before_first_file},
        {"sleep-while-pressed", sleep_while_pressed}, {"ring-turned-at-ready", ring_turned_at_ready},
        {"near-points", near_points}, {"inexact-lens", inexact_lens}, {"ends-at-infinity", ends_at_infinity},
        {"no-reading-at-first-exposure", no_reading_at_first_exposure},
        {"no-reading-between-frames", no_reading_between_frames}, {"no-reading-after-move", no_reading_after_move},
        {"reading-never-comes", reading_never_comes}, {"reading-lost-for-good", reading_lost_for_good},
        {"no-reading-in-guide", no_reading_in_guide},
    };
    camera.busy = lens_moving;
    camera_start();
    FM_StillDriveModesCollect_emit();
    FM_Event_dispatchState(__start_fm_ev_FM_BootScreenOn, __stop_fm_ev_FM_BootScreenOn);
    CHECK(still_drive && still_drive->enabled == &FM_focusBkt_enabled && key_filter && draw);
    FM_focusBkt_enabled = 1;
    FM_focusBkt_frames = 3;
    still_drive->chosen();
    camera_run(20);
    CHECK(FM_focusBkt_guide == 1);
    for (unsigned int i = 0; argc > 1 && i < sizeof scenarios / sizeof *scenarios; ++i)
        if (!strcmp(argv[1], scenarios[i].name)) return scenarios[i].run(), 0;
    printf("unknown scenario\n");
    return 2;
}
