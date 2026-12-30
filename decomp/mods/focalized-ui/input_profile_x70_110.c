#include "target_facts.generated.h"
#include "input_profile.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "focal_ui.h"
#include "focal_lazy_list.h"
#include "ui/record/frame_policy.h"
#include "fm_menu_declarations.h"
#include "fujimod_bindings.h"
#include "session.h"
#ifdef FM_MENU_my_menu
#include "my_menu_views.h"
#endif

extern struct shared_frame_policy frame_policy;
void ui_cancel_timer15(void);

/* Match stock ui_restart_timer17 (0x0104f340): 1500 ms. */
const unsigned int Focalized_inputQEditHoldMs = 1500u;

/* The d-pad codes are the raw UI key codes documented by x70_menu.h. The
 * remaining physical-control codes match control-mod.generated.json. */
enum {
    X70_INPUT_KEY_POWER = FOCALIZED_INPUT_KEY_POWER, /* OFF arrives as a release without a press. */
    X70_INPUT_KEY_OK = FOCALIZED_INPUT_KEY_OK,
    X70_INPUT_KEY_UP = FOCALIZED_INPUT_KEY_UP,
    X70_INPUT_KEY_DOWN = FOCALIZED_INPUT_KEY_DOWN,
    X70_INPUT_KEY_LEFT = FOCALIZED_INPUT_KEY_LEFT,
    X70_INPUT_KEY_RIGHT = FOCALIZED_INPUT_KEY_RIGHT,
    X70_INPUT_KEY_DISP_BACK = FOCALIZED_INPUT_KEY_DISP_BACK,
    X70_INPUT_KEY_S1 = FOCALIZED_INPUT_KEY_S1,
    X70_INPUT_KEY_REMOTE_S1 = FOCALIZED_INPUT_KEY_R1_S1,
    X70_INPUT_KEY_REMOTE2_S1 = FOCALIZED_INPUT_KEY_R2_S1,
    X70_INPUT_KEY_COMMAND_DIAL_LEFT = FOCALIZED_INPUT_KEY_CMDL_LEFT,
    X70_INPUT_KEY_COMMAND_DIAL_RIGHT = FOCALIZED_INPUT_KEY_CMDL_RIGHT,
    X70_INPUT_KEY_Q = FOCALIZED_INPUT_KEY_Q,
    X70_INPUT_KEY_PLAY = FOCALIZED_INPUT_KEY_PLAY,
    X70_INPUT_KEY_SIDE_FN = FOCALIZED_INPUT_KEY_FUNCTION2, /* KEY_FUNCTION2, the front side button */
    X70_INPUT_KEY_DELETE = FOCALIZED_INPUT_KEY_DELETE,
};

struct x70_input_binding {
    unsigned short key;
    unsigned char phase;
    unsigned char kind;      /* enum Focal_EventKind */
    unsigned char direction; /* enum Focal_Direction */
    signed char amount;
    unsigned char app_key;   /* enum Focalized_Key, for FOCAL_KEY */
};

#define MOVE_BINDING(key_code, key_phase, move_direction) \
    { (key_code), (key_phase), FOCAL_MOVE, (move_direction), 0, 0 }
#define EVENT_BINDING(key_code, event_kind) \
    { (key_code), FM_INPUT_KEY_PRESS, (event_kind), 0, 0, 0 }
#define ADJUST_BINDING(key_code, step_amount) \
    { (key_code), FM_INPUT_KEY_PRESS, FOCAL_ADJUST, 0, (step_amount), 0 }
#define KEY_BINDING(key_code, Focalized_Key) \
    { (key_code), FM_INPUT_KEY_PRESS, FOCAL_KEY, 0, 0, (Focalized_Key) }

static const struct x70_input_binding x70_input_bindings[] = {
    KEY_BINDING(X70_INPUT_KEY_SIDE_FN, FOCALIZED_KEY_MENU_STYLE),
    KEY_BINDING(FOCALIZED_INPUT_KEY_FUNCTION, FOCALIZED_KEY_TOP_FN),
#ifdef FM_MENU_my_menu
    KEY_BINDING(FOCALIZED_INPUT_KEY_AF_AE_LOCK, FOCALIZED_KEY_AF_AE_LOCK),
#endif
    MOVE_BINDING(X70_INPUT_KEY_UP, FM_INPUT_KEY_PRESS, FOCAL_UP),
    MOVE_BINDING(X70_INPUT_KEY_UP, FM_INPUT_KEY_REPEAT, FOCAL_UP),
    MOVE_BINDING(X70_INPUT_KEY_DOWN, FM_INPUT_KEY_PRESS, FOCAL_DOWN),
    MOVE_BINDING(X70_INPUT_KEY_DOWN, FM_INPUT_KEY_REPEAT, FOCAL_DOWN),
    MOVE_BINDING(X70_INPUT_KEY_LEFT, FM_INPUT_KEY_PRESS, FOCAL_LEFT),
    MOVE_BINDING(X70_INPUT_KEY_LEFT, FM_INPUT_KEY_REPEAT, FOCAL_LEFT),
    MOVE_BINDING(X70_INPUT_KEY_RIGHT, FM_INPUT_KEY_PRESS, FOCAL_RIGHT),
    MOVE_BINDING(X70_INPUT_KEY_RIGHT, FM_INPUT_KEY_REPEAT, FOCAL_RIGHT),
    EVENT_BINDING(X70_INPUT_KEY_OK, FOCAL_ACTIVATE),
    EVENT_BINDING(X70_INPUT_KEY_DISP_BACK, FOCAL_BACK),
    ADJUST_BINDING(X70_INPUT_KEY_COMMAND_DIAL_LEFT, -1),
    ADJUST_BINDING(X70_INPUT_KEY_COMMAND_DIAL_RIGHT, 1),
    KEY_BINDING(X70_INPUT_KEY_Q, FOCALIZED_KEY_QUICK_MENU),
    {X70_INPUT_KEY_Q, FM_INPUT_KEY_RELEASE, FOCAL_KEY, 0, 0, FOCALIZED_KEY_QUICK_MENU_RELEASE},
    KEY_BINDING(X70_INPUT_KEY_PLAY, FOCALIZED_KEY_PLAYBACK),
    {X70_INPUT_KEY_POWER, FM_INPUT_KEY_RELEASE, FOCAL_KEY, 0, 0, FOCALIZED_KEY_POWER_OFF},
    KEY_BINDING(X70_INPUT_KEY_DELETE, FOCALIZED_KEY_DELETE),
    KEY_BINDING(X70_INPUT_KEY_S1, FOCALIZED_KEY_CAPTURE),
    KEY_BINDING(X70_INPUT_KEY_REMOTE_S1, FOCALIZED_KEY_CAPTURE),
    KEY_BINDING(X70_INPUT_KEY_REMOTE2_S1, FOCALIZED_KEY_CAPTURE),
};

/* The Focal film editor owns the Fn key when its mod is present. */
struct FM_MenuView;
extern void FilmEditorMenu(const struct FM_MenuView *) __attribute__((weak));

int Focalized_inputEvent(unsigned int key, unsigned int phase, struct Focal_Event *out)
{
    unsigned int index;
    /* While the app has the keys, a button acting as another is that button,
     * as lib/bindings makes it at the shooting display: one acting as Q
     * closes Focal's Q menu as Q does. */
    if (Focalized_sessionAppOpen()) key = FM_Binding_keyActingAs(key);
    for (index = 0; index < sizeof x70_input_bindings / sizeof x70_input_bindings[0]; ++index) {
        const struct x70_input_binding *binding = &x70_input_bindings[index];
        if (binding->key != key || binding->phase != phase) continue;
        if ((binding->app_key == FOCALIZED_KEY_TOP_FN && !FilmEditorMenu) ||
            binding->app_key == FOCALIZED_KEY_AF_AE_LOCK) {
#ifdef FM_MENU_my_menu
            if (!Focalized_myMenuPinKey(binding->app_key)) continue;
#else
            continue;
#endif
        }
        *out = (struct Focal_Event){0};
        out->kind = binding->kind;
        out->direction = binding->direction;
        out->amount = binding->amount;
        out->key = binding->app_key;
        out->held = phase == FM_INPUT_KEY_REPEAT;
        return 1;
    }
    return 0;
}

unsigned int Focalized_inputKey(unsigned int key, unsigned int phase)
{
    struct Focal_Event event;
    return Focalized_inputEvent(key, phase, &event) && event.kind == FOCAL_KEY ? event.key : 0;
}

#undef MOVE_BINDING
#undef EVENT_BINDING
#undef ADJUST_BINDING
#undef KEY_BINDING

int Focalized_inputIsRelease(unsigned int phase)
{
    return phase == FM_INPUT_KEY_RELEASE;
}

/* Stock's MENU/OK press in REC restarts timer 15 (ui_restart_timer15,
 * 0x0103ca1c: 2700 ms), whose expiry (UI_EVT_TO_KEY_LOCK) toggles the
 * control lock. Its release opens the menu only while the timer runs, and
 * cancels it first (ui_u_route_record_request503_after_gate182, 0x00fc0330
 * family). */
static int menu_hold_running(void)
{
    return *(volatile int *)((char *)&frame_policy + FOCALIZED_KEY_LOCK_TIMER_OFFSET) != 0;
}

int Focalized_inputEntersMenu(unsigned int key, unsigned int phase,
                             enum Focalized_InputFocus focus)
{
    if (key != X70_INPUT_KEY_OK) return 0;
    if (focus == FOCALIZED_INPUT_PLAYBACK) return phase == FM_INPUT_KEY_PRESS;
    return focus == FOCALIZED_INPUT_SHOOTING && phase == FM_INPUT_KEY_RELEASE && menu_hold_running();
}

int Focalized_inputPreparesMenu(unsigned int key, unsigned int phase,
                                enum Focalized_InputFocus focus)
{
    return key == X70_INPUT_KEY_OK && phase == X70_MENU_KEY_PRESS && focus == FOCALIZED_INPUT_SHOOTING;
}

void Focalized_inputEndMenuHold(void)
{
    if (menu_hold_running()) ui_cancel_timer15();
}

int Focalized_inputIsPress(unsigned int phase) { return phase == FM_INPUT_KEY_PRESS; }

int Focalized_inputHasRelease(unsigned int key)
{
    return FM_Input_codeKind(key) == FM_INPUT_CODE_KEY &&
        key != X70_INPUT_KEY_COMMAND_DIAL_LEFT && key != X70_INPUT_KEY_COMMAND_DIAL_RIGHT;
}

int Focalized_inputEntersQ(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    return phase == FM_INPUT_KEY_PRESS && key == X70_INPUT_KEY_Q && focus == FOCALIZED_INPUT_SHOOTING;
}

/* Stock's timer 17 event (UI_EVT_TO_QUICK_MENU) is not a physical key: its Q
 * press handler in REC starts the timer, and its expiry opens stock's own Q
 * editor. */
int Focalized_inputIsQHold(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    return phase == FM_INPUT_KEY_PRESS && key == FOCALIZED_UI_EVENT_Q_HOLD &&
        focus == FOCALIZED_INPUT_SHOOTING;
}

unsigned int Focalized_inputContinuedKey(unsigned int key)
{
    return key == FOCALIZED_UI_EVENT_Q_HOLD ? X70_INPUT_KEY_Q : FM_INPUT_KEY_NOTIFICATION_MIN;
}

const struct Focal_ListPaging *Focalized_inputListPaging(void)
{
#if FOCALIZED_TOUCH_PANEL
    return 0;
#else
    return &Focal_listPaging;
#endif
}

int Focalized_inputQHeld(void)
{
    return FM_Input_keyHeld(X70_INPUT_KEY_Q);
}
