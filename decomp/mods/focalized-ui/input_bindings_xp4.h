/* Focalized UI's key bindings on the X-Processor 4 bodies: input_profile_xp4.c looks a stock key
 * up in the body's table, which input_bindings_xp4_dials.c (X-T3, X-T4, X-S10) or
 * input_bindings_xe4_201.c defines; mod.json's "target_sources" chooses one per body. */
#ifndef FOCALIZED_INPUT_BINDINGS_XP4_H
#define FOCALIZED_INPUT_BINDINGS_XP4_H

#include "input_profile.h"
#include "focal_ui.h"
#include "x70_menu.h"

/* MENU/OK keeps the toolkit's number on every X-Processor 4 body. */
enum { XP4_KEY_MENU_OK = 1 };

struct xp4_input_binding {
    unsigned short key;
    unsigned char phase;
    unsigned char kind;
    unsigned char direction;
    signed char amount;
    unsigned char app_key;
    unsigned char dial; /* which dial turned: FOCAL_DIAL_FRONT, or 0 */
};

#define MOVE_BINDING(key_code, key_phase, move_direction) \
    { (key_code), (key_phase), FOCAL_MOVE, (move_direction), 0, 0 }
#define EVENT_BINDING(key_code, event_kind) \
    { (key_code), X70_MENU_KEY_PRESS, (event_kind), 0, 0, 0 }
#define ADJUST_BINDING(key_code, step_amount) \
    { (key_code), X70_MENU_KEY_PRESS, FOCAL_ADJUST, 0, (step_amount), 0 }
#define KEY_BINDING(key_code, app_key_value) \
    { (key_code), X70_MENU_KEY_PRESS, FOCAL_KEY, 0, 0, (app_key_value) }
#define DIAL_BINDING(key_code, step_amount, which) \
    { (key_code), X70_MENU_KEY_PRESS, FOCAL_ADJUST, 0, (step_amount), 0, (which) }

extern const struct xp4_input_binding Focalized_xp4InputBindings[];
extern const unsigned int Focalized_xp4InputBindingCount;

#endif
