/* The roll on the camera: its exposures counted, the keys it takes, the
 * counter and the notices, the recipe kept for it, and saving it. The rules
 * are roll.c's and keys.c's. Nothing runs while nothing waits: a picture, a
 * key, a menu row, the settings or the camera's state starts the work, and it
 * runs again only while a roll waits to be saved, ended or given its recipe. */
#include "disposable.h"
#include "keys.h"
#include "fm_camera_state.h"
#include "fm_capture_sequence.h"
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_decimal.h"
#include "fm_features.h"
#include "fm_input.h"
#include "fm_input_keys.h"
#include "fm_menu.h"
#include "fm_menu_events.h"
#include "fm_recipe_slots.h"
#include "fm_still_run_events.h"
#include "fm_stock_display_notes.h"
#include "fm_work.h"
#include "x70_menu.h"

enum {
    WAIT_MS = 200,              /* between two looks at a roll that waits for the camera */
    NOTICE_MS = 3000,
    HOLD_MS = 800,              /* DISP/BACK held this long leaves the roll */
    WIND_MS = 1600,             /* the next click of a wind follows within this */
    UNREAD_MS = 5000,           /* PLAYBACK waits this long at most for an SD card's roll */
    SHOT_IDLE_LOOKS = 15,       /* 3 s: a full press with the camera still idle took no picture (AF failed) */
    SHOT_LOOKS = 150,           /* 30 s: a pending shot that is never counted */
    RECIPE_ATTEMPTS = 3,
};

/* For the walkthroughs: pictures counted, PLAYBACK presses taken, presses WIND
 * refused, the notice up and the last one the display showed. */
volatile unsigned int disposable_shots, disposable_blocked, disposable_wind_blocked;
volatile int disposable_notice, disposable_notice_drawn;

static volatile int unsaved, finished, starting;
static volatile unsigned int recipe_attempts;

static void look(void);
FM_WORK_DEFINE(roll_work, look, FM_PHASE_MAIN);
static void wake(void) { (void)FM_Work_schedule(&roll_work); }

/* ---- the camera ---- */

static int mode(void)
{
    const FM_CameraStateSample now = FM_CameraState_sample(FM_CAMERA_STATE_MODE);
    return now.valid & FM_CAMERA_STATE_MODE ? (int)now.values.mode : -1;
}

/* No capture under way, as far as the body tells. */
static bool shooting_idle(void)
{
    const FM_CameraStateSample now =
        FM_CameraState_sample(FM_CAMERA_STATE_CONTROLLER_IDLE | FM_CAMERA_STATE_REC_IDLE);
    if (now.valid & FM_CAMERA_STATE_CONTROLLER_IDLE) return now.values.controllerIdle;
    return (now.valid & FM_CAMERA_STATE_REC_IDLE) && now.values.recIdle;
}

static bool shooting_display(void)
{
    return x70_menu_rec_without_active_menu() && !FM_Menu_presenting();
}

/* ---- the counter and the notices ---- */

static void notice_over(void)
{
    disposable_notice = NOTICE_NONE;
    FM_StockDisplay_notesChanged();
}
FM_WORK_DEFINE(notice_work, notice_over, FM_PHASE_MAIN);

static void show_notice(enum roll_notice notice)
{
    disposable_notice = notice;
    FM_StockDisplay_notesChanged();
    (void)FM_Work_scheduleAfter(&notice_work, NOTICE_MS);
}

static void clear_notice(void)
{
    FM_Work_cancel(&notice_work);
    if (disposable_notice != NOTICE_NONE) notice_over();
}

static char *put_text(char *out, const char *text)
{
    while (*text) *out++ = *text++;
    *out = 0;
    return out;
}

static void put_left(char *out, const char *before, int left)
{
    out = put_text(out, before);
    put_text(FM_putDecimal(out, left > 0 ? (unsigned int)left : 0u), " LEFT");
}

static void write_notice(int notice, int left, char *out)
{
    switch (notice) {
    case NOTICE_BLOCKED: put_left(out, "ROLL IN PROGRESS: ", left); break;
    case NOTICE_PAUSED: put_left(out, "ROLL PAUSED: ", left); break;
    case NOTICE_COMPLETE: put_text(out, "ROLL COMPLETE"); break;
    case NOTICE_WIND: put_text(out, "WIND FILM: TURN DIAL"); break;
    case NOTICE_DRIVE: put_text(out, "WIND: SINGLE FRAME ONLY"); break;
    }
}

/* Stock's display task: reads only. */
static void read_notes(struct FM_StockDisplayNotes *out)
{
    const int notice = disposable_notice;
    if (FM_FEATURE_HIDDEN()) return;
    if (roll_running(&disposable)) {
        char *end = FM_putDecimal(out->counter, (unsigned int)disposable.left);
        put_text(end, roll_wind_blocks(&disposable) ? " WIND" : "");
        out->counts_film = true;
    }
    write_notice(notice, disposable.left, out->notice);
    if (x70_menu_rec_without_active_menu()) disposable_notice_drawn = notice;
}

/* ---- the recipe kept for the roll ---- */

static bool recipe_wanted(struct FM_RecipeSlots *slots)
{
    if (disposable.slot <= 0 || starting || !roll_running(&disposable) || recipe_attempts >= RECIPE_ATTEMPTS)
        return false;
    *slots = FM_RecipeSlots_read();
    return slots->present && slots->selected != disposable.slot;
}

static void apply_recipe(void)
{
    struct FM_RecipeSlots slots;
    if (recipe_wanted(&slots) && slots.idle && shooting_display()) {
        ++recipe_attempts;
        (void)FM_RecipeSlots_select(disposable.slot, 0);
    }
}

void disposable_recipe_chosen(void)
{
    recipe_attempts = 0;
    disposable_changed();
}

/* ---- the work ---- */

/* What the display was last asked to show. */
static unsigned int shown = ~0u;

static void look(void)
{
    struct FM_RecipeSlots slots;
    unsigned int now;
    bool waits = false;
    if (FM_FEATURE_HIDDEN()) return;        /* the roll is kept; showing the feature starts the work again */
    if (__sync_lock_test_and_set(&finished, 0)) show_notice(NOTICE_COMPLETE);
    if (disposable.size == 0 && disposable.left > 0) {
        if (!shooting_display()) waits = true;
        else if (roll_settle(&disposable)) unsaved = 1;
    }
    now = roll_running(&disposable) ? (unsigned int)disposable.left << 1 | (roll_wind_blocks(&disposable) != 0) : 0u;
    if (now != shown) {
        shown = now;
        FM_StockDisplay_notesChanged();
    }
    /* Without an SD card the roll runs in memory; the next one's roll replaces it. */
    if (unsaved && x70_settings_loaded(&disposable_settings)) {
        if (shooting_idle()) {
            unsaved = 0;
            FM_NativeSettingsRequestSave(&disposable_settings, 0);
        } else waits = true;
    }
    if (recipe_wanted(&slots)) {
        waits = true;
        if (slots.idle && shooting_display() && shooting_idle()) (void)x70_menu_post(apply_recipe);
    }
    if (waits) (void)FM_Work_scheduleAfter(&roll_work, WAIT_MS);
}

void disposable_changed(void)
{
    unsaved = 1;
    wake();
}

void disposable_loaded(void)
{
    recipe_attempts = 0;
    unsaved = 0;
}

static void settings_changed(const struct FM_SettingsChanged *event)
{
    (void)event;        /* this roll, or a recipe selected elsewhere */
    wake();
}
FM_ON(FM_SettingsChanged, settings_changed);
FM_ON_WORK(FM_CameraStateChanged, roll_work);
FM_ON_WORK(FM_FeaturesChanged, roll_work);

/* ---- a picture ---- */

/* The capture task, inside the shot window: the count is atomic, and the
 * rest is the work's. */
static void picture_taken(const struct FM_StillReached *still)
{
    enum roll_shot shot;
    (void)still;
    if (!FM_Work_ready() || FM_FEATURE_HIDDEN()) return;
    shot = roll_shot(&disposable);
    if (shot == ROLL_SHOT_NONE) return;
    roll_wind_after_shot(&disposable, 0);       /* no DIPTYCH: no pair is ever open */
    ++disposable_shots;
    unsaved = 1;
    if (shot == ROLL_SHOT_FINISHED) finished = 1;
    wake();
}
FM_ON(FM_StillReached, picture_taken);

/* ---- the keys ---- */

/* PLAYBACK waits for the SD card's roll after power on (its first read starts
 * about 1.2 s after it on the X-E2S, 2026-12-09) and after an SD card change,
 * but not for one that is never read. */
static volatile int reading = 1;
static void reading_over(void) { reading = 0; }
FM_WORK_DEFINE(reading_work, reading_over, FM_PHASE_MAIN);
static void card_changed(void)
{
    reading = 1;
    (void)FM_Work_scheduleAfter(&reading_work, UNREAD_MS);
}
FM_ON(FM_CardChanged, card_changed);

static bool roll_unread(void)
{
    return reading && FM_Cardio_ready() && x70_settings_load_status(&disposable_settings) == 0;
}

/* DISP/BACK held on the shooting display leaves the roll: it is kept, paused.
 * The press is stock's too, and its own long press may have opened a menu by
 * now (X-T20: FUNCTION (Fn) SETTING). */
static void leave_roll(void)
{
    if (!roll_pause(&disposable, true)) return;
    show_notice(NOTICE_PAUSED);
    disposable_changed();
}
static void held(void) { (void)x70_menu_post(leave_roll); }
FM_WORK_DEFINE(hold_work, held, FM_PHASE_MAIN);

static void wind_over(void) { disposable.wind_clicks = 0; }
FM_WORK_DEFINE(wind_work, wind_over, FM_PHASE_MAIN);

/* A full press took no picture: the film is as it was. */
static int shot_looks, shot_idle_looks;
static bool shot_busy;
static void shot_waits(void);
FM_WORK_DEFINE(shot_work, shot_waits, FM_PHASE_MAIN);
static void shot_waits(void)
{
    if (!disposable.wind_pending) return;
    if (!shooting_idle()) shot_busy = true;
    else ++shot_idle_looks;
    if (++shot_looks >= SHOT_LOOKS || (!shot_busy && shot_idle_looks >= SHOT_IDLE_LOOKS)) {
        roll_wind_shot_dropped(&disposable);
        wake();
        return;
    }
    (void)FM_Work_scheduleAfter(&shot_work, WAIT_MS);
}

static enum roll_key key_of(unsigned int code)
{
    switch (FM_Input_keyRole(code)) {
    case FM_InputKey_PLAY: return ROLL_KEY_PLAY;
    case FM_InputKey_DISP_BACK: return ROLL_KEY_BACK;
    case FM_InputKey_SHUTTER_FULL: return ROLL_KEY_SHUTTER;
    case FM_InputKey_REAR_DIAL_LEFT: return ROLL_KEY_DIAL_LEFT;
    case FM_InputKey_REAR_DIAL_RIGHT: return ROLL_KEY_DIAL_RIGHT;
    default: return ROLL_KEY_OTHER;
    }
}

/* The UI task. */
static int key_pressed(unsigned int code, unsigned int operation, unsigned int phase)
{
    static struct roll_keys keys;
    const enum roll_key key = key_of(code);
    struct roll_key_answer answer;
    struct roll_scene scene;
    int now;
    (void)operation;
    if (key == ROLL_KEY_OTHER || !FM_Work_ready()) return 0;
    now = mode();
    scene = (struct roll_scene){
        .shooting = now == FM_CAMERA_STATE_REC,
        .playback = now == FM_CAMERA_STATE_PLAYBACK,
        .menu = !shooting_display(),
        .series = !FM_CaptureSequence_isSingleFrame(),
        .unread = roll_unread(),
    };
    answer = roll_key(&disposable, &keys, key,
                      phase == FM_INPUT_KEY_PRESS ? ROLL_KEY_PRESS :
                      phase == FM_INPUT_KEY_RELEASE ? ROLL_KEY_RELEASE : ROLL_KEY_REPEAT, &scene);
    if (answer.notice != NOTICE_NONE) {
        if (answer.notice == NOTICE_BLOCKED) ++disposable_blocked;
        else ++disposable_wind_blocked;
        show_notice(answer.notice);
    }
    if (answer.hold_begins) (void)FM_Work_scheduleAfter(&hold_work, HOLD_MS);
    if (answer.hold_ends) FM_Work_cancel(&hold_work);
    if (answer.shot_pending) {
        shot_looks = shot_idle_looks = 0;
        shot_busy = false;
        (void)FM_Work_scheduleAfter(&shot_work, WAIT_MS);
        wake();
    }
    if (answer.clicked) (void)FM_Work_scheduleAfter(&wind_work, WIND_MS);
    if (answer.changed) disposable_changed();
    return answer.take;
}

/* ---- the menu's commands ---- */

/* The roll began, went on or ended. */
static void roll_changed(void)
{
    clear_notice();
    recipe_attempts = 0;
    disposable_changed();
    FM_MenuChanged_emit();
}

static void start_with_recipe(int result)
{
    starting = 0;
    if (result < 0) {
        /* The chosen slot was refused. Leave the roll there was alone until
         * another recipe is chosen or a new roll is started. */
        recipe_attempts = RECIPE_ATTEMPTS;
        return;
    }
    if (FM_FEATURE_HIDDEN()) return;
    roll_start(&disposable);
    roll_changed();
}

void disposable_start_roll(void)
{
    int result;
    if (!FM_Work_ready() || starting) return;
    if (disposable.slot <= 0 || !FM_RecipeSlots_read().present) {
        start_with_recipe(0);
        return;
    }
    starting = 1;
    result = FM_RecipeSlots_select(disposable.slot, start_with_recipe);
    if (result < 0) start_with_recipe(result);
}

void disposable_resume_roll(void)
{
    if (roll_pause(&disposable, false)) roll_changed();
}

void disposable_reset_roll(void)
{
    roll_reset(&disposable);
    roll_changed();
}

static void start(void)
{
    if (!FM_Work_prepare()) return;
    disposable.winder = FM_Input_keyCode(FM_InputKey_SHUTTER_FULL) && FM_Input_keyCode(FM_InputKey_REAR_DIAL_LEFT) &&
        FM_Input_keyCode(FM_InputKey_REAR_DIAL_RIGHT);
    (void)FM_StockDisplay_showNotes(read_notes);
    (void)FM_Input_keyFilterRegister(key_pressed);
    (void)FM_Work_scheduleAfter(&reading_work, UNREAD_MS);
    wake();
}
FM_ON(FM_BootScreenOn, start);
