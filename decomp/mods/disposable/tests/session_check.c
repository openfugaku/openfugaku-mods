/* The roll on a camera of fakes: pictures, keys and time come in, and what
 * stock keeps, what the display shows, what is saved and which recipe is
 * selected come out. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../session.c"

struct roll disposable;
struct x70_settings_file disposable_settings;

/* ---- the clock and the work ---- */
extern const FM_Work __start_fm_work[], __stop_fm_work[];
enum { WORKS = 16 };
static unsigned int now_ms, due[WORKS];
static bool waiting[WORKS];

int FM_Work_prepare(void) { return 1; }
int FM_Work_ready(void) { return 1; }
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms)
{
    assert(work - __start_fm_work < WORKS);
    due[work - __start_fm_work] = now_ms + ms;
    waiting[work - __start_fm_work] = true;
    return 1;
}
int FM_Work_schedule(const FM_Work *work) { return FM_Work_scheduleAfter(work, 0); }
void FM_Work_cancel(const FM_Work *work) { waiting[work - __start_fm_work] = false; }

static void pass(unsigned int ms)
{
    const unsigned int end = now_ms + ms, works = (unsigned int)(__stop_fm_work - __start_fm_work);
    for (;; ++now_ms) {
        for (unsigned int i = 0; i < works; ++i)
            if (waiting[i] && due[i] <= now_ms) {
                waiting[i] = false;
                __start_fm_work[i].run();
            }
        if (now_ms >= end) return;
    }
}
static bool idle(void)
{
    for (unsigned int i = 0; i < WORKS; ++i)
        if (waiting[i]) return false;
    return true;
}

/* ---- the camera ---- */
static int camera_mode = FM_CAMERA_STATE_REC, menu_open, tree_open, busy, single = 1, card = 1, load_status = 1;
static unsigned int saves, redraws, has_dial = 1;

int x70_menu_rec_without_active_menu(void) { return camera_mode == FM_CAMERA_STATE_REC && !menu_open; }
int x70_menu_post(void (*callback)(void)) { callback(); return 0; }
int FM_Menu_presenting(void) { return tree_open; }
void FM_MenuChanged_emit(void) {}
FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{
    FM_CameraStateSample sample = {.valid = required & (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE)};
    sample.values.mode = (unsigned char)camera_mode;
    sample.values.recIdle = !busy;
    return sample;
}
bool FM_CaptureSequence_isSingleFrame(void) { return single; }
int FM_Cardio_ready(void) { return card; }
int x70_settings_load_status(const struct x70_settings_file *file) { (void)file; return load_status; }
int x70_settings_loaded(const struct x70_settings_file *file) { return x70_settings_load_status(file) == 1; }
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    (void)ticket;
    assert(file == &disposable_settings);
    ++saves;
}

enum { CODE_PLAY = 10, CODE_BACK = 9, CODE_SHUTTER = 8, CODE_LEFT = 0x3c, CODE_RIGHT = 0x3d, CODE_MENU = 1 };
unsigned int FM_Input_keyCode(enum FM_InputKey key)
{
    return key == FM_InputKey_SHUTTER_FULL ? CODE_SHUTTER : has_dial;
}
enum FM_InputKey FM_Input_keyRole(unsigned int code)
{
    switch (code) {
    case CODE_PLAY: return FM_InputKey_PLAY;
    case CODE_BACK: return FM_InputKey_DISP_BACK;
    case CODE_SHUTTER: return FM_InputKey_SHUTTER_FULL;
    case CODE_LEFT: return FM_InputKey_REAR_DIAL_LEFT;
    case CODE_RIGHT: return FM_InputKey_REAR_DIAL_RIGHT;
    case CODE_MENU: return FM_InputKey_MENU_OK;
    }
    return FM_InputKey_NONE;
}
static FM_InputKeyFilterFn filter;
int FM_Input_keyFilterRegister(FM_InputKeyFilterFn fn) { filter = fn; return 0; }
static int down(unsigned int code) { return filter(code, 0, FM_INPUT_KEY_PRESS); }
static int up(unsigned int code) { return filter(code, 0, FM_INPUT_KEY_RELEASE); }

static void (*notes)(struct FM_StockDisplayNotes *);
int FM_StockDisplay_showNotes(void (*read)(struct FM_StockDisplayNotes *out)) { notes = read; return 0; }
void FM_StockDisplay_notesChanged(void) { ++redraws; }
static bool shows(const char *counter, const char *notice)
{
    struct FM_StockDisplayNotes seen = {{0}, false, {0}};
    notes(&seen);
    if (strcmp(seen.counter, counter) || strcmp(seen.notice, notice)) {
        printf("shown \"%s\" \"%s\"\n", seen.counter, seen.notice);
        return false;
    }
    return true;
}

FM_EVENT_DEFINE(FM_StillReached);
FM_EVENT_DEFINE(FM_SettingsChanged);
static void picture(void) { FM_StillReached_emit(&(struct FM_StillReached){0}); }

/* ---- the recipes ---- */
static struct FM_RecipeSlots recipes = {true, true, 0};
static int refused;
static FM_RecipeSlotSelected told;
static void slots_asked(const struct FM_RecipeSlotsQuery *query) { *query->slots = recipes; }
FM_ON(FM_RecipeSlotsQuery, slots_asked);
static void name_asked(const struct FM_RecipeSlotNameQuery *query) { (void)query; }
FM_ON(FM_RecipeSlotNameQuery, name_asked);
static void select_asked(const struct FM_RecipeSlotSelectAsked *asked)
{
    *asked->result = refused ? -4 : 0;
    if (refused) return;
    told = asked->done;                 /* the file loads, then the recipe applies */
    if (!told) recipes.selected = asked->slot;
}
FM_ON(FM_RecipeSlotSelectAsked, select_asked);

/* ---- what a person does ---- */
static void begin(int size, int wind)
{
    disposable = (struct roll){.size = size, .winder = disposable.winder, .options = {[ROLL_WIND] = wind}};
    disposable_start_roll();
    pass(1000);
    saves = 0;
}

static void a_roll(void)
{
    begin(24, 0);
    assert(disposable.left == 24 && shows("24", "") && idle());
    picture();
    pass(0);
    assert(disposable.left == 23 && shows("23", "") && disposable_shots == 1);
    pass(300);
    assert(saves == 1 && idle());
    assert(down(CODE_PLAY) && up(CODE_PLAY) && disposable_blocked == 1);
    assert(shows("23", "ROLL IN PROGRESS: 23 LEFT") && disposable_notice_drawn == NOTICE_BLOCKED);
    pass(3100);
    assert(shows("23", "") && !disposable_notice && idle());
    assert(!down(CODE_MENU) && !up(CODE_MENU) && !down(CODE_SHUTTER) && !up(CODE_SHUTTER) && !down(CODE_LEFT));
    disposable.left = 1;
    busy = 1;                           /* saving waits for the camera */
    picture();
    pass(1000);
    assert(shows("", "ROLL COMPLETE") && saves == 1 && !down(CODE_PLAY));
    busy = 0;
    pass(300);
    assert(saves == 2);
    pass(3000);
    assert(shows("", "") && idle());
    picture();
    pass(100);
    assert(disposable_shots == 2);
}

static void turned_off(void)
{
    begin(24, 0);
    menu_open = 1;
    disposable.size = 0;                /* the menu applies what the cursor passes */
    disposable_changed();
    pass(500);
    assert(disposable.left == 24 && shows("", ""));
    disposable.size = 36;
    disposable_changed();
    pass(500);
    assert(roll_running(&disposable) && disposable.left == 24);
    disposable.size = 0;
    disposable_changed();
    pass(500);
    menu_open = 0;
    pass(300);
    assert(!disposable.left && idle());
}

static void left_and_resumed(void)
{
    begin(12, 0);
    assert(!down(CODE_BACK));
    pass(500);
    assert(!up(CODE_BACK));             /* a press: DISP's own */
    pass(1000);
    assert(!disposable.paused);
    assert(!down(CODE_BACK));
    menu_open = 1;                      /* stock's own long press */
    pass(900);
    menu_open = 0;
    assert(!up(CODE_BACK) && disposable.paused && shows("", "ROLL PAUSED: 12 LEFT"));
    assert(!down(CODE_PLAY));
    picture();
    assert(disposable.left == 12);
    pass(3100);
    disposable_resume_roll();
    pass(300);
    assert(roll_running(&disposable) && shows("12", "") && down(CODE_PLAY) && up(CODE_PLAY));
    disposable_reset_roll();
    pass(300);
    assert(!disposable.left && shows("", "") && idle());
}

static void wound(void)
{
    begin(12, 1);
    assert(!down(CODE_SHUTTER) && !up(CODE_SHUTTER) && shows("12 WIND", ""));
    assert(down(CODE_SHUTTER) && up(CODE_SHUTTER));             /* its picture is not taken yet */
    picture();
    pass(300);
    assert(shows("11 WIND", "WIND FILM: TURN DIAL") && disposable.unwound);
    pass(3100);
    assert(down(CODE_LEFT) && up(CODE_LEFT) && down(CODE_LEFT) && up(CODE_LEFT));
    pass(1700);                                                 /* too slow */
    assert(disposable.wind_clicks == 0);
    assert(down(CODE_LEFT) && down(CODE_RIGHT) && down(CODE_RIGHT));
    pass(300);
    assert(shows("11", "") && !disposable.unwound && !down(CODE_LEFT));
    /* A full press that takes no picture. */
    assert(!down(CODE_SHUTTER) && roll_wind_blocks(&disposable));
    pass(2600);
    assert(roll_wind_blocks(&disposable));
    pass(600);
    assert(!roll_wind_blocks(&disposable) && shows("11", ""));
    /* One that is under way for long is waited for. */
    assert(!down(CODE_SHUTTER));
    busy = 1;
    pass(400);
    busy = 0;
    pass(10000);
    assert(roll_wind_blocks(&disposable));
    pass(20000);
    assert(!roll_wind_blocks(&disposable));
    single = 0;
    assert(down(CODE_SHUTTER) && up(CODE_SHUTTER) && shows("11", "WIND: SINGLE FRAME ONLY"));
    single = 1;
    pass(3100);
    assert(idle());
}

static void with_a_recipe(void)
{
    disposable = (struct roll){.size = 27, .slot = 4};
    recipes.selected = 1;
    disposable_start_roll();
    assert(!disposable.left && told);
    recipes.selected = 4;
    told(0);
    pass(300);
    assert(disposable.left == 27 && idle());
    recipes.selected = 2;               /* another one is chosen meanwhile */
    menu_open = 1;
    FM_SettingsChanged_emit(&(struct FM_SettingsChanged){0});
    pass(500);
    assert(recipes.selected == 2);
    menu_open = 0;
    pass(300);
    assert(recipes.selected == 4 && idle());
    refused = 1;                        /* the roll there was goes on, and is not nagged */
    disposable.left = 9;
    recipes.selected = 0;
    disposable_start_roll();
    pass(1000);
    assert(disposable.left == 9 && idle());
    refused = 0;
    disposable_recipe_chosen();
    pass(300);
    assert(recipes.selected == 4);
    recipes = (struct FM_RecipeSlots){false, false, 0};
    disposable_start_roll();
    assert(disposable.left == 27);
}

static void at_power_on(void)
{
    disposable = (struct roll){0};
    load_status = 0;
    reading = 1;
    start();
    assert(down(CODE_PLAY) && up(CODE_PLAY) && shows("", ""));
    disposable = (struct roll){.size = 24, .left = 2};
    disposable_loaded();
    load_status = 1;
    FM_SettingsChanged_emit(&(struct FM_SettingsChanged){0});
    pass(100);
    assert(shows("2", "") && !saves);
    load_status = 0;                    /* an SD card that is never read */
    disposable = (struct roll){0};
    pass(5000);
    assert(!down(CODE_PLAY) && !up(CODE_PLAY));
    card_changed();
    assert(down(CODE_PLAY) && up(CODE_PLAY));
    load_status = 1;
    pass(6000);
    assert(disposable.winder == 0 && idle());
}

int main(void)
{
    start();
    assert(disposable.winder);
    pass(6000);
    a_roll();
    turned_off();
    left_and_resumed();
    wound();
    with_a_recipe();
    saves = 0;
    feature_hidden = 1;
    disposable.left = 5;
    picture();
    pass(1000);
    assert(disposable.left == 5 && shows("", ""));
    feature_hidden = 0;
    has_dial = 0;
    at_power_on();
    return 0;
}

int feature_hidden;
