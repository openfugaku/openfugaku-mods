#include "../input_profile.h"
#include "focal_ui.h"
#include "x70_menu.h"

struct xt20_input_binding {
    unsigned short key;
    unsigned char phase;
    unsigned char kind;
    unsigned char direction;
    signed char amount;
    unsigned char app_key;
    unsigned char dial;     /* FOCAL_DIAL_*: the dial the event comes from */
};

#define MOVE_BINDING(key_code, key_phase, move_direction) \
    { (key_code), (key_phase), FOCAL_MOVE, (move_direction), 0, 0, FOCAL_DIAL_NONE }
#define EVENT_BINDING(key_code, event_kind) \
    { (key_code), X70_MENU_KEY_PRESS, (event_kind), 0, 0, 0, FOCAL_DIAL_NONE }
#define ADJUST_BINDING(key_code, step_amount) \
    { (key_code), X70_MENU_KEY_PRESS, FOCAL_ADJUST, 0, (step_amount), 0, FOCAL_DIAL_NONE }
#define KEY_BINDING(key_code, app_key_value) \
    { (key_code), X70_MENU_KEY_PRESS, FOCAL_KEY, 0, 0, (app_key_value), FOCAL_DIAL_NONE }
/* A dial's detent: its own event, the dial identified so a page can give it a
 * surface of its own (the tone curve's front = highlights, rear = shadows). */
#define DIAL_BINDING(key_code, event_kind, move_direction, step_amount, dial_id) \
    { (key_code), X70_MENU_KEY_PRESS, (event_kind), (move_direction), (step_amount), 0, (dial_id) }

static const struct xt20_input_binding xt20_input_bindings[] = {
    MOVE_BINDING(XPP_KEY_UP, X70_MENU_KEY_PRESS, FOCAL_UP),
    MOVE_BINDING(XPP_KEY_UP, X70_MENU_KEY_REPEAT, FOCAL_UP),
    MOVE_BINDING(XPP_KEY_DOWN, X70_MENU_KEY_PRESS, FOCAL_DOWN),
    MOVE_BINDING(XPP_KEY_DOWN, X70_MENU_KEY_REPEAT, FOCAL_DOWN),
    MOVE_BINDING(XPP_KEY_LEFT, X70_MENU_KEY_PRESS, FOCAL_LEFT),
    MOVE_BINDING(XPP_KEY_LEFT, X70_MENU_KEY_REPEAT, FOCAL_LEFT),
    MOVE_BINDING(XPP_KEY_RIGHT, X70_MENU_KEY_PRESS, FOCAL_RIGHT),
    MOVE_BINDING(XPP_KEY_RIGHT, X70_MENU_KEY_REPEAT, FOCAL_RIGHT),
#ifdef XPP_MENU_STICK_EVENTS
    MOVE_BINDING(XPP_MENU_STICK_UP, X70_MENU_KEY_PRESS, FOCAL_UP),
    MOVE_BINDING(XPP_MENU_STICK_UP, X70_MENU_KEY_REPEAT, FOCAL_UP),
    MOVE_BINDING(XPP_MENU_STICK_DOWN, X70_MENU_KEY_PRESS, FOCAL_DOWN),
    MOVE_BINDING(XPP_MENU_STICK_DOWN, X70_MENU_KEY_REPEAT, FOCAL_DOWN),
    MOVE_BINDING(XPP_MENU_STICK_LEFT, X70_MENU_KEY_PRESS, FOCAL_LEFT),
    MOVE_BINDING(XPP_MENU_STICK_LEFT, X70_MENU_KEY_REPEAT, FOCAL_LEFT),
    MOVE_BINDING(XPP_MENU_STICK_RIGHT, X70_MENU_KEY_PRESS, FOCAL_RIGHT),
    MOVE_BINDING(XPP_MENU_STICK_RIGHT, X70_MENU_KEY_REPEAT, FOCAL_RIGHT),
    EVENT_BINDING(XPP_MENU_STICK_PUSH, FOCAL_ACTIVATE),
#endif
    EVENT_BINDING(XPP_KEY_EXE_M, FOCAL_ACTIVATE),
    EVENT_BINDING(XPP_KEY_DISP_B, FOCAL_BACK),
    /* The rear dial sends CMD, the front one CMD2. */
    DIAL_BINDING(XPP_KEY_CMD_LEFT, FOCAL_ADJUST, 0, -1, FOCAL_DIAL_REAR),
    DIAL_BINDING(XPP_KEY_CMD_RIGHT, FOCAL_ADJUST, 0, 1, FOCAL_DIAL_REAR),
    DIAL_BINDING(XPP_KEY_CMD2_L, FOCAL_MOVE, FOCAL_UP, 0, FOCAL_DIAL_FRONT),
    DIAL_BINDING(XPP_KEY_CMD2_R, FOCAL_MOVE, FOCAL_DOWN, 0, FOCAL_DIAL_FRONT),
    KEY_BINDING(XPP_KEY_K_Q, FOCALIZED_KEY_QUICK_MENU),
    { XPP_KEY_K_Q, X70_MENU_KEY_RELEASE, FOCAL_KEY, 0, 0,
      FOCALIZED_KEY_QUICK_MENU_RELEASE, FOCAL_DIAL_NONE },
    KEY_BINDING(XPP_KEY_K_PLAY, FOCALIZED_KEY_PLAYBACK),
    KEY_BINDING(XPP_KEY_S1, FOCALIZED_KEY_CAPTURE),
    /* The two command-dial presses are the menu's SET (graph board, 2026-12-03:
     * the rear dial's press, 0x2025, pushes the focused row's child table in
     * stock's REC menu). Left unmapped they went to stock, which moved its menu
     * beneath a page Focal kept drawing: a rail with no rows. The front dial's
     * press (0x201f) does nothing in stock's menu; the X-T3's Focal binds its
     * rear dial press to OK, so both presses activate here. Outside the menu
     * neither is taken: the page passes them on, and REC keeps stock's Fn. */
    EVENT_BINDING(XPP_KEY_CMD_PUSH_REAR_DIAL, FOCAL_ACTIVATE),
    EVENT_BINDING(XPP_KEY_CMD2_PUSH, FOCAL_ACTIVATE),
    /* The AE-L, AF-L, Fn and Delete buttons: stock locks focus and exposure,
     * opens Fn1's page on a hold and ignores Delete in REC, so the profile
     * only makes app keys of them. The page takes them inside the menu; REC
     * keeps stock's (the router returns before consuming while the page is
     * closed). Presses only: a taken press's release is swallowed by the
     * router's held key, as the rear dial's push is. */
    KEY_BINDING(XPP_KEY_AE_LOCK, FOCALIZED_KEY_AE_LOCK),
    KEY_BINDING(XPP_KEY_AF_LOCK, FOCALIZED_KEY_AF_LOCK),
    KEY_BINDING(XPP_KEY_FN1, FOCALIZED_KEY_FN1),
    KEY_BINDING(XPP_KEY_DELETE, FOCALIZED_KEY_DELETE),
};

/* The body's mode controls (XPP_FOCAL_LIVE_PICKER_EXIT_KEYS: drive dial detents, and
 * the X-T20's auto lever): cancel before passing one, or a power switch event, to
 * stock. The power switch can notify on release. */
static const struct { unsigned short first, last; } live_picker_exit_keys[] = {
    XPP_FOCAL_LIVE_PICKER_EXIT_KEYS
};

int Focalized_xt20InputLeavesLivePicker(unsigned int key, unsigned int phase)
{
    unsigned int i;
    if (key == XPP_KEY_POWER) return 1;
    if (phase != X70_MENU_KEY_PRESS) return 0;
    for (i = 0; i < sizeof live_picker_exit_keys / sizeof live_picker_exit_keys[0]; ++i)
        if (key >= live_picker_exit_keys[i].first && key <= live_picker_exit_keys[i].last) return 1;
    return 0;
}

int Focalized_inputEvent(unsigned int key, unsigned int phase, struct Focal_Event *out)
{
    unsigned int index;
    for (index = 0; index < sizeof xt20_input_bindings / sizeof xt20_input_bindings[0]; ++index) {
        const struct xt20_input_binding *binding = &xt20_input_bindings[index];
        if (binding->key != key || binding->phase != phase) continue;
        *out = (struct Focal_Event){0};
        out->kind = binding->kind;
        out->direction = binding->direction;
        out->amount = binding->amount;
        out->key = binding->app_key;
        out->dial = binding->dial;
        return 1;
    }
    return 0;
}

unsigned int Focalized_inputKey(unsigned int key, unsigned int phase)
{
    struct Focal_Event event;
    return Focalized_inputEvent(key, phase, &event) && event.kind == FOCAL_KEY ? event.key : 0;
}

int Focalized_inputIsPress(unsigned int phase)
{
    return phase == X70_MENU_KEY_PRESS;
}

int Focalized_inputIsRelease(unsigned int phase)
{
    return phase == X70_MENU_KEY_RELEASE;
}

/* The menu opens on the press itself. */
int Focalized_inputPreparesMenu(unsigned int key, unsigned int phase,
                                enum Focalized_InputFocus focus)
{
    (void)key; (void)phase; (void)focus;
    return 0;
}

int Focalized_inputEntersMenu(unsigned int key, unsigned int phase,
                             enum Focalized_InputFocus focus)
{
    /* MENU opens stock's menu and Q stock's Q menu: the page follows either. */
    return (key == XPP_KEY_EXE_M || key == XPP_KEY_K_Q) && phase == X70_MENU_KEY_PRESS &&
        focus == FOCALIZED_INPUT_SHOOTING;
}

/* The menu opens on MENU/OK's press: stock sees no hold to end. */
void Focalized_inputEndMenuHold(void) {}

#undef MOVE_BINDING
#undef EVENT_BINDING
#undef ADJUST_BINDING
#undef DIAL_BINDING
#undef KEY_BINDING
