/* Focalized UI's keys on X-Processor 5 bodies, by the roles the input
 * service names (lib/input): MENU/OK opens the menu from the shooting
 * display at rest in MENU STYLE FUJIMOD (style.c decides, and leaves the
 * key to stock whenever the app cannot open); inside the app the stick or
 * the selector moves, MENU/OK activates and DISP/BACK goes back. The rear
 * dial's push, the entry while MENU/OK stayed stock's, is stock's again. */
#include "fm_input.h"
#include "fm_input_keys.h"
#include "fm_log.h"
#include "focal_ui.h"
#include "focal_lazy_list.h"
#include "input_profile.h"
#include "xp5_style.h"

/* No Q app on this generation yet. */
const unsigned int Focalized_inputQEditHoldMs = 1500u;

int Focalized_inputEvent(unsigned int key, unsigned int phase, struct Focal_Event *out)
{
    const enum FM_InputKey role = FM_Input_keyRole(key);
    const int press = phase == FM_INPUT_KEY_PRESS;
    const int repeat = phase == FM_INPUT_KEY_REPEAT;
    struct Focal_Event event = {0};
    switch (role) {
    case FM_InputKey_UP: event.kind = FOCAL_MOVE; event.direction = FOCAL_UP; break;
    case FM_InputKey_DOWN: event.kind = FOCAL_MOVE; event.direction = FOCAL_DOWN; break;
    case FM_InputKey_LEFT: event.kind = FOCAL_MOVE; event.direction = FOCAL_LEFT; break;
    case FM_InputKey_RIGHT: event.kind = FOCAL_MOVE; event.direction = FOCAL_RIGHT; break;
    case FM_InputKey_MENU_OK:
    case FM_InputKey_STICK_PUSH:
        if (!press) return 0;
        event.kind = FOCAL_ACTIVATE;
        break;
    case FM_InputKey_DISP_BACK:
        if (!press) return 0;
        event.kind = FOCAL_BACK;
        break;
    case FM_InputKey_REAR_DIAL_LEFT:
    case FM_InputKey_REAR_DIAL_RIGHT:
        if (!press) return 0;
        event.kind = FOCAL_ADJUST;
        event.amount = role == FM_InputKey_REAR_DIAL_LEFT ? -1 : 1;
        break;
    case FM_InputKey_FRONT_DIAL_LEFT:
    case FM_InputKey_FRONT_DIAL_RIGHT:
        /* Stock's menu turns screens of rows with the front dial, on into the
         * neighboring tab (MenuTabsPage.c). */
        if (!press) return 0;
        event.kind = FOCAL_KEY;
        event.key = role == FM_InputKey_FRONT_DIAL_RIGHT ? FOCALIZED_KEY_SCREEN_NEXT : FOCALIZED_KEY_SCREEN_PREVIOUS;
        event.dial = FOCAL_DIAL_FRONT;
        break;
    case FM_InputKey_SHUTTER_HALF:
        if (!press) return 0;
        event.kind = FOCAL_KEY;
        event.key = FOCALIZED_KEY_CAPTURE;
        break;
    case FM_InputKey_PLAY:
        if (!press) return 0;
        event.kind = FOCAL_KEY;
        event.key = FOCALIZED_KEY_PLAYBACK;
        break;
    default:
        return 0;
    }
    if (event.kind == FOCAL_MOVE && !press && !repeat) return 0;
    *out = event;
    return 1;
}

unsigned int Focalized_inputKey(unsigned int key, unsigned int phase)
{
    struct Focal_Event event;
    return Focalized_inputEvent(key, phase, &event) && event.kind == FOCAL_KEY ? event.key : 0;
}

int Focalized_inputIsPress(unsigned int phase) { return phase == FM_INPUT_KEY_PRESS; }
int Focalized_inputIsRelease(unsigned int phase) { return phase == FM_INPUT_KEY_RELEASE; }

/* MENU/OK's press opens the app, as stock's opens its menu: only at the
 * shooting display at rest (the focus; not in playback, the Q menu,
 * stock's menu or a dialog, nor while stock works on a key such as a half
 * press). The press and its release are the app's together: the session
 * takes the press, and the runtime keeps the release of a press it took.
 * A long press is a press: the app opens at its start (stock's MENU/OK
 * hold is not stock's while the app is the menu). */
int Focalized_inputEntersMenu(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    if (phase != FM_INPUT_KEY_PRESS || FM_Input_keyRole(key) != FM_InputKey_MENU_OK) return 0;
    return Focalized_xp5MenuKeyOpens(focus == FOCALIZED_INPUT_SHOOTING);
}

int Focalized_inputPreparesMenu(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    (void)key;
    (void)phase;
    (void)focus;
    return 0;
}

/* The entry is a press, and its release is the app's: no hold of stock's
 * is left running. */
void Focalized_inputEndMenuHold(void) {}

/* While the app is open every key of the body is the app's, those without
 * a role here too (AE-L, Fn2, the lens-side lever): none reaches stock
 * behind the app. A key is what the input provider calls one
 * (FM_Input_codeKind): stock's notifications, the power switch's message
 * and the body's states (eye sensor, cables, cards, dial positions) are no
 * keys and stay stock's. The half press, PLAY and Q stay stock's too: the
 * first two leave the app (stock shoots or plays back), Q has no app here.
 * Pairing is the provider's: a repeat or release goes where its press went
 * (lib/input/xp5), so a key pressed under the app and released after it
 * closed reaches stock not at all, and one pressed before it opened reaches
 * stock whole. */
int Focalized_inputKeptFromStockScreen(unsigned int key)
{
    const enum FM_InputKey role = FM_Input_keyRole(key);
    return FM_Input_codeKind(key) == FM_INPUT_CODE_KEY && role != FM_InputKey_SHUTTER_HALF &&
        role != FM_InputKey_PLAY && role != FM_InputKey_Q;
}

/* The open app's answer for a key and the count of dropped ones, as
 * open_keys.c gives them on the bodies whose kept keys are a list of key
 * numbers; here the list is the rule above. */
unsigned int Focalized_inputKeysDropped;

void Focalized_inputDropKey(unsigned int key)
{
    ++Focalized_inputKeysDropped;
    FM_LOG_TEXT("FUI key dropped", key);
}

int Focalized_inputOpenAppKey(unsigned int key, unsigned int phase, int taken)
{
    if (taken) return 1;
    if (!Focalized_inputKeptFromStockScreen(key)) return 0;
    Focalized_inputDropKey(phase << 16 | key);
    return 1;
}

int Focalized_inputHasRelease(unsigned int key)
{
    return FM_Input_codeKind(key) == FM_INPUT_CODE_KEY;
}

int Focalized_inputEntersQ(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    (void)key;
    (void)phase;
    (void)focus;
    return 0;
}

int Focalized_inputIsQHold(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    (void)key;
    (void)phase;
    (void)focus;
    return 0;
}

/* The body's full press has no role here (FM_InputKey). */
unsigned int Focalized_inputHalfPress(unsigned int key)
{
    (void)key;
    return FM_INPUT_KEY_NOTIFICATION_MIN;
}

unsigned int Focalized_inputContinuedKey(unsigned int key)
{
    (void)key;
    return FM_INPUT_KEY_NOTIFICATION_MIN;
}

const struct Focal_ListPaging *Focalized_inputListPaging(void) { return &Focal_listPaging; }
int Focalized_inputQHeld(void) { return 0; }
