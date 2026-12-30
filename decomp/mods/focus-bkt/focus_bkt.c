/* FOCUS BKT, after the X-T4, X-T5 and X100VI: one press takes FRAMES photos,
 * moving the focus STEP toward infinity between them and waiting INTERVAL
 * before each next frame.
 *
 * The user's own shot is frame 1. lib/capture-sequence takes the rest: it
 * waits for each picture, asks what comes next once the camera is at rest, and
 * tells how the series ended. FOCUS BKT answers with the lens move, INTERVAL
 * and the next picture. Where every frame lies is planned once, from the
 * lens's position at frame 1, by the same function READY shows its FRAMES
 * from (move.c).
 * AUTO, after the newer bodies' AUTO mode, takes the frames between two
 * points instead of FRAMES and STEP, as many as the depth of field needs for
 * them to overlap, after the X100VI's: the shooting display asks for the
 * nearest point, set with MENU/OK, then the farthest, then shows READY with
 * FRAMES and STEP. A full press there shoots from the lens's position, the
 * farthest point, back to the nearest, both included. BACK keeps stock's role,
 * as in the other DRIVE modes.
 * It runs in manual focus only: with the focus switch on S or C a shot is
 * one frame, and AUTO shows no prompt.
 * NOTES.md has the addresses and the unmeasured parts. */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_camera_state.h"
#include "fm_capture_sequence.h"
#include "fm_picture_effects.h"
#include "fm_focus.h"
#include "fm_power_hold.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "move.h"
#include "prompt.h"
#include "fm_still_drive_mode.h"
#include "fm_drive_mode_records.h"

/* Every FRAMES choice is a picker row with its own label and menu text
 * entry; 999 rows froze the X-E2S when the picker opened (2026-12-01). From
 * the close end, STEP 1 reaches infinity in about 150 frames on an XF23mmF1.4 R. */
#define FRAMES_MAX 100
#define STEPS 10
#define INTERVALS 11                /* 0 to 10 s */
#define MOVE_LIMIT_MS 2000          /* a lens that has not begun to move by then will not */
#define READING_LIMIT_MS 2000       /* a series waits this long for a lens that gives no position */

/* ---- Settings ---------------------------------------------------------- */

X70_SHARED volatile int FM_focusBkt_enabled;
X70_SHARED volatile int FM_focusBkt_frames = 10;      /* 1..FRAMES_MAX */
X70_SHARED volatile int FM_focusBkt_step = 5;         /* 1..10 */
X70_SHARED volatile int FM_focusBkt_interval;         /* seconds, 0..10 */
X70_SHARED volatile int FM_focusBkt_mode;             /* MODE_MANUAL, MODE_AUTO */
/* The guide: whether START and, in AUTO, END are set, and START's lens
 * position; not saved, as a lens change makes them meaningless. A series
 * begins wherever the lens is, so END is only known to be set. `guide` is the
 * screen shown: 1 set START, 2 set END, 3 READY, 0 none. */
X70_SHARED volatile int FM_focusBkt_start;
X70_SHARED volatile int FM_focusBkt_startSet;
X70_SHARED volatile int FM_focusBkt_endSet;
X70_SHARED volatile int FM_focusBkt_guide;
enum { MODE_MANUAL, MODE_AUTO };
static char settings_buffer[96];

static int read_int(const struct x70_json *json, const char *key, int low, int high, volatile int *out)
{
    int token = x70_json_find(json, 0, key), value;
    if (token < 0) return 0;
    if (x70_json_integer(json, token, &value) < 0 || value < low || value > high) return -22;
    *out = value;
    return 1;
}

static int focus_bkt_decode(const char *text, int length)
{
    jsmntok_t tokens[11];
    struct x70_json json;
    int found = 0, result, token;
    if (x70_json_parse(&json, text, length, tokens, 11) || tokens[0].type != JSMN_OBJECT)
        return -22;
    token = x70_json_find(&json, 0, "enabled");
    if (token >= 0) {
        if (tokens[token].type != JSMN_PRIMITIVE || (text[tokens[token].start] != 't' && text[tokens[token].start] != 'f'))
            return -22;
        FM_focusBkt_enabled = text[tokens[token].start] == 't';
        ++found;
    }
    if ((result = read_int(&json, "frames", 1, FRAMES_MAX, &FM_focusBkt_frames)) < 0) return result;
    found += result;
    if ((result = read_int(&json, "step", 1, STEPS, &FM_focusBkt_step)) < 0) return result;
    found += result;
    if ((result = read_int(&json, "interval", 0, INTERVALS - 1, &FM_focusBkt_interval)) < 0) return result;
    found += result;
    if ((result = read_int(&json, "mode", MODE_MANUAL, MODE_AUTO, &FM_focusBkt_mode)) < 0) return result;
    found += result;
    return found == tokens[0].size ? 1 : -22;
}

static void put_int(struct x70_json_writer *w, const char *key, int value, int *first)
{
    x70_json_text(w, *first ? "{\"" : ",\"");
    x70_json_text(w, key);
    x70_json_text(w, "\":");
    x70_json_int(w, value);
    *first = 0;
}

/* Defaults (OFF, 10 frames, step 5, 0 s, MANUAL) are omitted. */
static int focus_bkt_encode(struct x70_json_writer *w)
{
    int first = 1;
    if (FM_focusBkt_enabled) {
        x70_json_text(w, "{\"enabled\":true");
        first = 0;
    }
    if (FM_focusBkt_frames != 10) put_int(w, "frames", FM_focusBkt_frames, &first);
    if (FM_focusBkt_step != 5) put_int(w, "step", FM_focusBkt_step, &first);
    if (FM_focusBkt_interval) put_int(w, "interval", FM_focusBkt_interval, &first);
    if (FM_focusBkt_mode) put_int(w, "mode", FM_focusBkt_mode, &first);
    x70_json_text(w, first ? "{}" : "}");
    return w->error ? -28 : 0;
}
X70_SHARED struct x70_settings_file focus_bkt_settings =
    X70_SETTINGS_SECTION("focus_bkt", focus_bkt_decode, focus_bkt_encode,
                         settings_buffer, sizeof settings_buffer, 0);

/* ---- Series ------------------------------------------------------------ */

/* The UI task's; the task that draws the shooting display reads the settings
 * and START. The shared words are for camera reads. */
X70_SHARED volatile int FM_focusBkt_taken;          /* pictures of the running series, 0 when none runs */
X70_SHARED struct FocusBkt_Plan FM_focusBkt_plan;   /* its frames, or the last one's */
X70_SHARED volatile int FM_focusBkt_infinity;       /* stock's infinity position at its frame 1 */
X70_SHARED volatile int FM_focusBkt_last_position;  /* where its last move began */
X70_SHARED volatile int FM_focusBkt_last_move;      /* and how far the lens went */
X70_SHARED volatile int FM_focusBkt_stop;           /* how the last one ended: 1 + enum FM_PictureSeriesEnd */
static bool power_held;                             /* AUTO POWER OFF waits for the running series */
static bool planned;                                /* FM_focusBkt_plan is the running series' */
/* Between two frames; times are next_frame's `waited`. */
static bool move_asked, unread;
static unsigned int asked_at, unread_since;

static int auto_mode(void) { return FM_focusBkt_mode == MODE_AUTO; }

int FocusBkt_active(void)
{
    return FM_focusBkt_enabled && !FM_FEATURE_HIDDEN() && FM_CaptureSequence_isSingleFrame();
}

/* The series a press takes from where the lens is now. READY shows it and
 * frame 1 fixes it. AUTO spaces by stock's depth of field for the lens and
 * aperture. False while the lens gives no position. */
static bool plan_now(struct FocusBkt_Plan *plan)
{
    int16_t position;
    int depth;
    if (!FM_Focus_position(&position)) return false;
    if (!auto_mode()) {
        *plan = FocusBkt_planManual(position, FM_Focus_infinity(), FM_focusBkt_step, FM_focusBkt_frames);
        return true;
    }
    depth = FM_Focus_depthOfField();
    if (!depth) depth = FocusBkt_fallbackDepth(FM_Focus_fNumber());
    *plan = FocusBkt_planAuto(position, FM_focusBkt_start, depth, FRAMES_MAX);
    return true;
}
int FocusBkt_plan(int *frames, int *step)
{
    struct FocusBkt_Plan plan;
    if (!plan_now(&plan)) return 0;
    *frames = plan.frames;
    *step = auto_mode() ? FocusBkt_stepOf(&plan) : FM_focusBkt_step;
    return 1;
}

/* The guide's screen now, none while a series runs. MANUAL has no END:
 * its READY follows START. */
static void show_guide(void)
{
    const int step = FocusBkt_active() && !FM_focusBkt_taken ?
        (FM_focusBkt_endSet ? 3 : FM_focusBkt_startSet ? (auto_mode() ? 2 : 3) : 1) : 0;
    if (step == FM_focusBkt_guide) return;
    FM_focusBkt_guide = step;
    FocusBkt_showPrompt(step);
}

/* At frame 1, or before the first move when the lens gave no position then. */
static void plan_series(void)
{
    planned = plan_now(&FM_focusBkt_plan);
    if (!planned) return;
    FM_focusBkt_infinity = FM_Focus_infinity();
    FM_focusBkt_last_position = FM_focusBkt_plan.first;
}
static void show_left(int taken)
{
    if (planned) FocusBkt_showLeft(FM_focusBkt_plan.frames - taken);
}

static void frame_exposed(unsigned int number)
{
    if (number == 1) {
        FM_focusBkt_plan = (struct FocusBkt_Plan){0};
        FM_focusBkt_last_move = FM_focusBkt_stop = 0;
        plan_series();
        power_held = FM_PowerHold_take() == 0;
    }
    FM_focusBkt_taken = (int)number;
    show_left((int)number);
    show_guide();
}

/* Between two frames: move the lens, wait INTERVAL, take the next. The lens is
 * never moved from a position it did not give. */
static int next_frame(unsigned int taken, unsigned int waited)
{
    int16_t position;
    if (!FocusBkt_active()) return FM_CaptureSeries_end(FM_PictureSeriesEnd_ABANDONED);
    if (!FM_Focus_isManual()) return FM_CaptureSeries_end(FM_PictureSeriesEnd_INTERRUPTED);
    if (!waited) move_asked = unread = false;
    if (planned && (int)taken >= FM_focusBkt_plan.frames) return FM_CaptureSeries_end(FM_PictureSeriesEnd_COMPLETE);
    if (!FM_Focus_position(&position)) {
        if (!unread) unread_since = waited;
        unread = true;
        return waited - unread_since < READING_LIMIT_MS ? (int)FM_CaptureSeriesStep_WAIT :
            FM_CaptureSeries_end(FM_PictureSeriesEnd_INTERRUPTED);
    }
    unread = false;
    if (!planned) {
        plan_series();
        show_left((int)taken);
        return FM_CaptureSeriesStep_WAIT;
    }
    if (!move_asked) {
        move_asked = true;
        asked_at = waited;
        FM_focusBkt_last_position = position;
        FM_Focus_startMove((int16_t)FocusBkt_move(&FM_focusBkt_plan, (int)taken, position));
        return FM_CaptureSeriesStep_WAIT;
    }
    /* The move may begin after it was asked for. A lens that stays is at the end of its travel. */
    if (position == FM_focusBkt_last_position)
        return waited - asked_at < MOVE_LIMIT_MS ? (int)FM_CaptureSeriesStep_WAIT : FM_CaptureSeries_end(FM_PictureSeriesEnd_LIMIT);
    if (waited < (unsigned int)FM_focusBkt_interval * 1000) return FM_CaptureSeriesStep_WAIT;
    FM_focusBkt_last_move = position - FM_focusBkt_last_position;
    FM_Focus_endMove();
    return FM_CaptureSeriesStep_TAKE;
}

static void series_ended(enum FM_PictureSeriesEnd reason)
{
    FM_Focus_endMove();
    if (power_held) FM_PowerHold_give();
    power_held = false;
    FM_focusBkt_stop = 1 + (int)reason;
    FM_focusBkt_taken = FM_focusBkt_startSet = FM_focusBkt_endSet = 0;
    FocusBkt_showLeft(0);
    show_guide();
}
static const struct FM_CaptureSeries series = {
    .exposed = frame_exposed, .next = next_frame, .ended = series_ended};

/* A shot starts a series in manual focus only, and in AUTO from READY only: any other is one frame. */
static int series_wanted(void)
{
    return FocusBkt_active() && FM_Focus_isManual() && (auto_mode() ? FM_focusBkt_endSet : FM_focusBkt_frames > 1);
}
static void picture_exposed(void)
{
    if (series_wanted()) (void)FM_CaptureSequence_startSeries(&series);
}
FM_ON(FM_PictureExposed, picture_exposed);

/* Each frame is saved without the effects drawn over a finished photo and
 * marked as one of a series, so a stack of it gets them once. */
static void series_asked(const struct FM_PictureSeriesAsked *asked)
{
    *asked->series |= series_wanted();
}
FM_ON(FM_PictureSeriesAsked, series_asked);

/* A ring turn while the guide asks for a point counts as activity, as a key
 * press does (kit 143: the camera slept while focusing by hand). */
void FM_Focus_turned(void)
{
    if (FM_focusBkt_guide == 1 || FM_focusBkt_guide == 2) FM_PowerHold_restart();
}

/* ---- Menu -------------------------------------------------------------- */

static const struct FM_ActionChoiceDeclaration on_off[] = {{"OFF", 0, 0, "off"}, {"ON", 1, 0, "on"}};
static const struct FM_ActionChoiceDeclaration modes[] = {{"MANUAL", MODE_MANUAL, 0, "manual"}, {"AUTO", MODE_AUTO, 0, "auto"}};

/* An option's key is the number it stands for. */
static void number_option(struct FM_ActionOption *out, unsigned int value, const char *unit)
{
    char digits[4];
    int length = 0, i = 0;
    out->key = value;
    out->allowed = true;
    do digits[length++] = (char)('0' + value % 10); while ((value /= 10) && length < 4);
    while (length) out->caption.utf8[i++] = digits[--length];
    while (*unit) out->caption.utf8[i++] = *unit++;
    out->caption.utf8[i] = 0;
}
static int frames_count(uint32_t item) { (void)item; return FRAMES_MAX; }
static int steps_count(uint32_t item) { (void)item; return STEPS; }
static int intervals_count(uint32_t item) { (void)item; return INTERVALS; }
static void count_option(uint32_t item, int index, struct FM_ActionOption *out)
{ (void)item; number_option(out, (unsigned int)index + 1, ""); }
static void seconds_option(uint32_t item, int index, struct FM_ActionOption *out)
{ (void)item; number_option(out, (unsigned int)index, "s"); }

/* Choosing FOCUS BKT or a MODE starts the guide over from its first screen. */
static void restart_guide(uint32_t item, int value)
{
    (void)item;
    (void)value;
    FM_focusBkt_startSet = FM_focusBkt_endSet = 0;
    show_guide();
    FocusBkt_showPrompt(FM_focusBkt_guide);  /* the focus-mode warning follows FOCUS BKT */
}
FM_ACTION(focus_bkt_enabled, .label = "FOCUS BKT", .value = &FM_focusBkt_enabled,
          FM_CHOICES(on_off), .changed = restart_guide, .settings = &focus_bkt_settings);
FM_ACTION(focus_bkt_mode, .label = "MODE", .value = &FM_focusBkt_mode,
          FM_CHOICES(modes), .changed = restart_guide, .settings = &focus_bkt_settings);
FM_ACTION(focus_bkt_frames, .label = "FRAMES", .value = &FM_focusBkt_frames,
          .count = frames_count, .option = count_option, .option_limit = FRAMES_MAX,
          .settings = &focus_bkt_settings);
FM_ACTION(focus_bkt_step, .label = "STEP", .value = &FM_focusBkt_step,
          .count = steps_count, .option = count_option, .option_limit = STEPS,
          .settings = &focus_bkt_settings);
FM_ACTION(focus_bkt_interval, .label = "INTERVAL", .value = &FM_focusBkt_interval,
          .count = intervals_count, .option = seconds_option, .option_limit = INTERVALS,
          .settings = &focus_bkt_settings);

enum FM_MenuStatus FocusBkt_pageStatus(void)
{
    return FM_FEATURE_HIDDEN() || !FM_focusBkt_enabled || !FM_CaptureSequence_isSingleFrame() ?
        FM_MenuStatus_HIDDEN : FM_MenuStatus_ENABLED;
}

static int manual_mode(void) { return !auto_mode(); }
#if defined(FM_DRIVE_MODE_RECORDS)
/* Rows of stock's own list: its BKT SETTING page. */
FM_DRIVE_MODE_PAGE_OPENER(focus_bkt_setting_item, 0x13, "FOCUS BKT SETTING");
FM_DRIVE_MODE_ACTION_RECORD(focus_bkt_mode_item, focus_bkt_setting_item, 1, "MODE", focus_bkt_mode, 2, 0);
FM_DRIVE_MODE_ACTION_RECORD(focus_bkt_frames_item, focus_bkt_setting_item, 2, "FRAMES", focus_bkt_frames, FRAMES_MAX, manual_mode);
FM_DRIVE_MODE_ACTION_RECORD(focus_bkt_step_item, focus_bkt_setting_item, 3, "STEP", focus_bkt_step, STEPS, manual_mode);
FM_DRIVE_MODE_ACTION_RECORD(focus_bkt_interval_item, focus_bkt_setting_item, 4, "INTERVAL", focus_bkt_interval, INTERVALS, 0);
#define DRIVE_ITEM 0
#else
enum FM_MenuStatus FocusBkt_manualStatus(void) { return manual_mode() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN; }
FM_MENU(focus_bkt_setting, PAGE("FOCUS BKT SETTING", STATUS(FocusBkt_pageStatus)));
FM_MENU_ATTACH(focus_bkt_setting, AFTER(film_simulation_bkt));
/* ON/OFF has no row of its own: stock's DRIVE screen chooses FOCUS BKT as a
 * DRIVE mode. Its value row sits in a page that is never shown, so the setting
 * stays applicable and its item's icon is that choice's icon. */
enum FM_MenuStatus FocusBkt_drivePageStatus(void) { return FM_MenuStatus_HIDDEN; }
FM_MENU(focus_bkt_drive, PAGE("FOCUS BKT", STATUS(FocusBkt_drivePageStatus)));
FM_MENU_ATTACH(focus_bkt_drive, IN(focus_bkt_setting), ORDER(9));
FM_MENU(focus_bkt_enabled, VALUE(focus_bkt_enabled));
FM_MENU_ATTACH(focus_bkt_enabled, IN(focus_bkt_drive));
FM_MENU(focus_bkt_mode, VALUE(focus_bkt_mode));
FM_MENU_ATTACH(focus_bkt_mode, IN(focus_bkt_setting), ORDER(0));
FM_MENU(focus_bkt_frames, VALUE(focus_bkt_frames, STATUS(FocusBkt_manualStatus)));
FM_MENU_ATTACH(focus_bkt_frames, IN(focus_bkt_setting), ORDER(3));
FM_MENU(focus_bkt_step, VALUE(focus_bkt_step, STATUS(FocusBkt_manualStatus)));
FM_MENU_ATTACH(focus_bkt_step, IN(focus_bkt_setting), ORDER(4));
FM_MENU(focus_bkt_interval, VALUE(focus_bkt_interval));
FM_MENU_ATTACH(focus_bkt_interval, IN(focus_bkt_setting), ORDER(5));
extern const struct x70_menu_item focus_bkt_enabled_item;
#define DRIVE_ITEM (&focus_bkt_enabled_item)
#endif

FM_FEATURE("FOCUS BKT");

static int hidden(void) { return FM_FEATURE_HIDDEN(); }
static void drive_chosen(void) { restart_guide(0, 0); }
static const struct FM_StillDriveMode drive_mode = {
    .name = "focus_bkt", .item = DRIVE_ITEM, .enabled = &FM_focusBkt_enabled,
    .hidden = hidden, .chosen = drive_chosen};
static void offer_drive_mode(void) { (void)FM_StillDriveMode_register(&drive_mode); }
FM_ON(FM_StillDriveModesCollect, offer_drive_mode);

/* The guide's screens, on the shooting display only (never inside a menu, stock's
 * or a presenter's): MENU/OK sets START, then END in AUTO, at the lens's position.
 * A taken key's repeats and release go with it; MENU/OK at READY opens stock's menu. */
#define KEY_OK 1
static unsigned int key_taken;
static int shooting_display(void)
{
    int (*presenter)(void) = x70_menu_presenter_open;
    return x70_menu_rec_without_active_menu() && !(presenter && presenter());
}
static int guide_key(unsigned int code, unsigned int operation, unsigned int phase)
{
    int guide = FM_focusBkt_guide;
    (void)operation;
    if (code != KEY_OK) return 0;
    if (phase != FM_INPUT_KEY_PRESS) {
        if (code != key_taken) return 0;
        if (phase == FM_INPUT_KEY_RELEASE) key_taken = 0;
        return 1;
    }
    if (!guide || guide == 3 || !FM_Focus_isManual() ||
        FM_CameraState_mode() != FM_CAMERA_STATE_REC || !FM_CameraState_recIdle() || !shooting_display())
        return 0;
    key_taken = code;
    if (guide == 1) {
        int16_t position = 0;
        if (!FM_Focus_position(&position) && auto_mode()) return 1; /* no START yet: the key asks again */
        FM_focusBkt_start = position;
        FM_focusBkt_startSet = 1;
    } else {
        FM_focusBkt_endSet = 1;
    }
    show_guide();
    return 1;
}

/* Not on the UI task, as the guide is. */
static void loaded(const struct FM_SettingsChanged *changed)
{
    if (changed->file != &focus_bkt_settings) return;
    FM_focusBkt_enabled = FM_StillDriveMode_enabled(&drive_mode, FM_focusBkt_enabled);
    (void)x70_menu_post(show_guide);
}
FM_ON(FM_SettingsChanged, loaded);

static void start(void)
{
    x70_settings_start(&focus_bkt_settings, 300);
    (void)FM_Input_keyFilterRegister(guide_key);
}
FM_ON(FM_BootScreenOn, start);
