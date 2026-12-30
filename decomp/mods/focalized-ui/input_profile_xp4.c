/* Focalized UI's input profile on the X-Processor 4 bodies: a stock key and phase become a Focal
 * event through the body's binding table (input_bindings_xp4.h). */
#include "input_bindings_xp4.h"

/* How long Q is held to open EDIT/SAVE QUICK MENU: stock's own hold, the 0x5dc ms timer
 * quick_hold_timer_arm (0x01ccb094) starts. */
const unsigned int Focalized_inputQEditHoldMs = 1500u;

int Focalized_inputEvent(unsigned int key, unsigned int phase, struct Focal_Event *out)
{
    unsigned int index;
    for (index = 0; index < Focalized_xp4InputBindingCount; ++index) {
        const struct xp4_input_binding *binding = &Focalized_xp4InputBindings[index];
        if (binding->key != key || binding->phase != phase) continue;
        *out = (struct Focal_Event){0};
        out->kind = binding->kind;
        out->direction = binding->direction;
        out->amount = binding->amount;
        out->key = binding->app_key;
        out->dial = binding->dial;
        return 1;
    }
    unsigned int app_key = Focalized_inputMyMenuKey(key, phase);
    if (!app_key) return 0;
    *out = (struct Focal_Event){0};
    out->kind = FOCAL_KEY;
    out->key = app_key;
    return 1;
}

int Focalized_inputStickDiagonal(unsigned int key)
{
    const unsigned int step = key - FOCAL_XP4_KEY_STICK_DIAGONALS;
    return FOCAL_XP4_KEY_STICK_DIAGONALS && step < 8u && !(step & 1u);
}

int Focalized_inputOnlyMoves(unsigned int key, unsigned int phase)
{
    struct Focal_Event event;
    if (Focalized_inputStickDiagonal(key)) return 1; /* no page binds one */
    return Focalized_inputEvent(key, phase, &event) &&
        !(event.kind == FOCAL_KEY && (event.key == FOCALIZED_KEY_CAPTURE || event.key == FOCALIZED_KEY_PLAYBACK));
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
    return key == XP4_KEY_MENU_OK && phase == X70_MENU_KEY_PRESS &&
        focus == FOCALIZED_INPUT_SHOOTING;
}

