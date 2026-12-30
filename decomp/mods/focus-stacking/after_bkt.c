/* FOCUS BKT SETTING > FOCUS STACKING: when ON, a FOCUS BKT series of two or
 * more that took every frame or stopped at infinity is stacked right after
 * its last shot is saved; one the camera stopped early is refused. */
#include "fm_event.h"
#include "fm_work.h"
#include "fm_capture_sequence.h"
#include "fm_camera_state.h"
#include "fm_playback_edit.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "fm_action_declare.h"
#include "fm_drive_mode_records.h"
#include "fm_menu_declare.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_json.h"
#include "focus_stacking.h"

X70_SHARED volatile int FM_focusStacking_enabled;
static char settings_buffer[24];

static int settings_decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int token;
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT) return -22;
    token = x70_json_find(&json, 0, "enabled");
    if (token < 0) return tokens[0].size ? -22 : 1;
    if (tokens[token].type != JSMN_PRIMITIVE || (text[tokens[token].start] != 't' && text[tokens[token].start] != 'f'))
        return -22;
    FM_focusStacking_enabled = text[tokens[token].start] == 't';
    return tokens[0].size == 1 ? 1 : -22;
}

/* OFF, the default, is omitted. */
static int settings_encode(struct x70_json_writer *w)
{
    x70_json_text(w, FM_focusStacking_enabled ? "{\"enabled\":true}" : "{}");
    return w->error ? -28 : 0;
}
X70_SHARED struct x70_settings_file focus_stacking_settings =
    X70_SETTINGS_SECTION("focus_stacking", settings_decode, settings_encode,
                         settings_buffer, sizeof settings_buffer, 0);

static const struct FM_ActionChoiceDeclaration on_off[] = {{"OFF", 0, 0, "off"}, {"ON", 1, 0, "on"}};
FM_ACTION(focus_stacking_enabled, .label = "FOCUS STACKING", .value = &FM_focusStacking_enabled,
          FM_CHOICES(on_off), .settings = &focus_stacking_settings);
#if defined(FM_DRIVE_MODE_RECORDS)
FM_DRIVE_MODE_ACTION_RECORD(focus_stacking_item, focus_bkt_setting_item, 5, "FOCUS STACKING", focus_stacking_enabled, 2, 0);
#else
FM_MENU(focus_stacking_enabled, VALUE(focus_stacking_enabled));
FM_MENU_ATTACH(focus_stacking_enabled, IN(focus_bkt_setting), ORDER(6));
#endif

/* The flow: PLAY pressed, RESIZE asked for, the stack being made, then what to do once stock answers: show the saved
 * stack, go back to shooting, or say why there is none until a key (FAIL, then NOTICE). */
enum { IDLE, OPENING, RESIZING, STACKING, SHOW, LEAVE, FAIL, NOTICE };
X70_SHARED volatile unsigned int FocusStacking_auto;
static unsigned int interrupted; /* the series stopped early: it is refused, with stock's CANNOT EXECUTE or our notice */
static unsigned int series_shots, back_early;
static void resize_ended(void);

/* PLAY shows the last shot within about a second. Stock sometimes never answers it, as when another UI event came in while
 * it opened (kit 111 round 5, R110): if playback shows the last shot by then, RESIZE is asked for anyway (combined-27
 * runs 1 and 3 opened playback on it and gave up). Otherwise, or when RESIZE is never answered (kit 128 B), the flow
 * leaves playback with no edit, back to shooting, so keys are never held for good. */
#define OPEN_MS 5000u
#define RESIZE_MS 15000u
X70_SHARED volatile unsigned int FocusStacking_unopened, FocusStacking_unanswered; /* for USB readback */

static void resize(void);

static void abandon(void)
{
    if (FocusStacking_auto == OPENING && FM_CameraState_mode() == FM_CAMERA_STATE_PLAYBACK) {
        ++FocusStacking_unanswered;
        FM_PlaybackEdit_forgetShown();
        resize();
        if (FocusStacking_auto == RESIZING) return;
        FocusStacking_auto = OPENING;
    }
    if (FocusStacking_auto != OPENING && FocusStacking_auto != RESIZING) return;
    FM_PlaybackEdit_forgetShown();
    FocusStacking_auto = IDLE;
    FocusStacking_progressed();
    ++FocusStacking_unopened;
    if (FM_CameraState_mode() == FM_CAMERA_STATE_PLAYBACK) (void)FM_PlaybackEdit_play(0);
}
static void post_abandon(void) { (void)x70_menu_post(abandon); }
FM_WORK_DEFINE(open_work, post_abandon, FM_PHASE_OVERLAYS);

/* The last shot is shown: ask stock's RESIZE for it, which stacks the series. */
static void resize(void)
{
    if (FocusStacking_auto != OPENING) return;
    FM_Work_cancel(&open_work);
    if (FM_CameraState_mode() == FM_CAMERA_STATE_PLAYBACK && FM_PlaybackEdit_resizeShown(resize_ended)) {
        FocusStacking_auto = RESIZING;
        (void)FM_Work_scheduleAfter(&open_work, RESIZE_MS);
    } else {
        FocusStacking_auto = IDLE;
        FocusStacking_progressed();
    }
}

/* FOCUS BKT posts its prompt's redraw after the series' end, and that redraw's UI event, arriving while PLAY opens, made
 * stock skip PLAY's answer (kit 132 A1: a 19-frame series never stacked). Pressed from a post of its own, PLAY follows it. */
static void press_play(void)
{
    if (FocusStacking_auto != OPENING || FM_PlaybackEdit_play(resize)) return;
    FM_Work_cancel(&open_work);
    FocusStacking_auto = IDLE;
    FocusStacking_progressed();
}

static void series_ended(const struct FM_PictureSeriesEnded *ended)
{
    if (!FM_focusStacking_enabled || ended->shots < 2 || FocusStacking_auto != IDLE)
        return;
    interrupted = ended->reason == FM_PictureSeriesEnd_INTERRUPTED;
    series_shots = ended->shots;
    back_early = 0;
    FocusStacking_auto = OPENING;
    if (x70_menu_post(press_play)) FocusStacking_auto = IDLE;
    else {
        FM_CaptureSequence_showResult();
        (void)FM_Work_scheduleAfter(&open_work, OPEN_MS);
        FocusStacking_progressed();
    }
}
FM_ON(FM_PictureSeriesEnded, series_ended);

X70_SHARED volatile unsigned int FocusStacking_autoRuns; /* for USB readback */

enum FocusStacking_Auto FocusStacking_takeAuto(unsigned int *shots)
{
    int automatic = FocusStacking_auto == RESIZING;
    FocusStacking_auto = automatic ? STACKING : IDLE;
    FocusStacking_autoRuns += (unsigned int)automatic;
    *shots = series_shots;
    return !automatic ? FocusStacking_Auto_NONE : interrupted ? FocusStacking_Auto_REFUSED :
        back_early ? FocusStacking_Auto_CANCELED : FocusStacking_Auto_STACK;
}

enum FocusStacking_Hold FocusStacking_holding(void)
{
    unsigned int now = FocusStacking_auto;
    return now == IDLE ? FocusStacking_Hold_NONE : now == OPENING ? FocusStacking_Hold_OPENING :
        now == RESIZING ? FocusStacking_Hold_RESIZING : now == NOTICE ? FocusStacking_Hold_NOTICE : FocusStacking_Hold_STACKING;
}

void FocusStacking_back(void)
{
    back_early |= FocusStacking_auto == OPENING || FocusStacking_auto == RESIZING;
}

void FocusStacking_ended(enum FocusStacking_End end)
{
    if (FocusStacking_auto == STACKING)
        FocusStacking_auto = end == FocusStacking_End_SAVED ? SHOW : end == FocusStacking_End_CANCELED ? LEAVE : FAIL;
}

/* DISP/BACK on the shown stack goes back to shooting by stock's PLAY; stock's playback would only change its display.
 * Any other key, or leaving playback, keeps stock's BACK. */
#define KEY_BACK 9u
static unsigned int previewing, back_taken;

static void leave(void)
{
    if (FM_CameraState_mode() == FM_CAMERA_STATE_PLAYBACK) (void)FM_PlaybackEdit_play(0);
}

int FocusStacking_stackShown(void) { return (int)previewing; }

void FocusStacking_noticeSeen(void)
{
    if (FocusStacking_auto != NOTICE) return;
    FocusStacking_auto = IDLE;
    FocusStacking_progressed();
    (void)x70_menu_post(leave);
}

FM_WORK_DEFINE(previewing_work, FocusStacking_progressed, FM_PHASE_OVERLAYS);

static void stop_previewing(void)
{
    if (!previewing) return;
    previewing = 0;
    (void)FM_Work_schedule(&previewing_work); /* not now: mode events also reach here while the mods load */
}

static int back_leaves(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code >= X70_MENU_KEY_NOTIFICATION_MIN) return 0;
    if (phase != X70_MENU_KEY_PRESS) return code == KEY_BACK && back_taken; /* its repeats and release */
    back_taken = previewing && code == KEY_BACK && FM_CameraState_mode() == FM_CAMERA_STATE_PLAYBACK &&
        !x70_menu_post(leave);
    stop_previewing();
    return (int)back_taken;
}

static void mode_changed(void)
{
    if (FM_CameraState_mode() != FM_CAMERA_STATE_PLAYBACK) {
        back_taken = 0;
        stop_previewing();
    }
}
FM_ON(FM_CameraStateChanged, mode_changed);

/* Stock has answered RESIZE: the saved stack is shown, as stock shows a new photo; a canceled one goes back to shooting,
 * as does a RESIZE that ended before it stacked anything; a failed one says so until a key, then goes back to shooting
 * (kit 136 A1 ended with nothing on the screen); a refused series leaves stock's message, or gets
 * the same notice where stock has none. */
static void resize_ended(void)
{
    unsigned int then = FocusStacking_auto;
    FocusStacking_auto = IDLE;
    if (then == SHOW) previewing = (unsigned int)FM_PlaybackEdit_showSaved();
    else if (then == FAIL) FocusStacking_auto = NOTICE;
    else if (then == LEAVE || then == RESIZING) (void)FM_PlaybackEdit_play(0);
    FocusStacking_progressed();
}

/* lib/playback-edit waits for stock's answers in the UI events. */
static void (*observed_before)(unsigned int, unsigned int, unsigned int);
static void observe(unsigned int code, unsigned int argument, unsigned int phase)
{
    void (*answered)(void) = FM_PlaybackEdit_answered(code, argument);
    if (answered)
        (void)x70_menu_post(answered);
    if (observed_before)
        observed_before(code, argument, phase);
}

static void start(void)
{
    (void)x70_settings_start(&focus_stacking_settings, 300);
    observed_before = x70_menu_input_observer;
    x70_menu_input_observer = observe;
    (void)FM_Input_keyFilterRegister(back_leaves);
}
FM_ON(FM_BootScreenOn, start);
