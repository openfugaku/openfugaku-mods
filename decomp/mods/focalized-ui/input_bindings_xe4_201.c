/* The X-E4 2.01: the focus stick's four directions, whose press is the body's single MENU/OK
 * contact; MENU/OK, DISP/BACK, the shutter's half press and PLAY keep the toolkit's numbers. The
 * body has no rear command dial among its located contacts, so nothing binds one. */
#include "input_bindings_xp4.h"

enum {
    XE4_KEY_UP = 58,
    XE4_KEY_DOWN = 62,
    XE4_KEY_LEFT = 64,
    XE4_KEY_RIGHT = 60,
    XE4_KEY_S1 = 7,
    XE4_KEY_BACK = 9,
    XE4_KEY_PLAY = 10,
};

const struct xp4_input_binding Focalized_xp4InputBindings[] = {
    MOVE_BINDING(XE4_KEY_UP, X70_MENU_KEY_PRESS, FOCAL_UP),
    MOVE_BINDING(XE4_KEY_UP, X70_MENU_KEY_REPEAT, FOCAL_UP),
    MOVE_BINDING(XE4_KEY_DOWN, X70_MENU_KEY_PRESS, FOCAL_DOWN),
    MOVE_BINDING(XE4_KEY_DOWN, X70_MENU_KEY_REPEAT, FOCAL_DOWN),
    MOVE_BINDING(XE4_KEY_LEFT, X70_MENU_KEY_PRESS, FOCAL_LEFT),
    MOVE_BINDING(XE4_KEY_LEFT, X70_MENU_KEY_REPEAT, FOCAL_LEFT),
    MOVE_BINDING(XE4_KEY_RIGHT, X70_MENU_KEY_PRESS, FOCAL_RIGHT),
    MOVE_BINDING(XE4_KEY_RIGHT, X70_MENU_KEY_REPEAT, FOCAL_RIGHT),
    EVENT_BINDING(XP4_KEY_MENU_OK, FOCAL_ACTIVATE),
    EVENT_BINDING(XE4_KEY_BACK, FOCAL_BACK),
    KEY_BINDING(XE4_KEY_PLAY, FOCALIZED_KEY_PLAYBACK),
    KEY_BINDING(XE4_KEY_S1, FOCALIZED_KEY_CAPTURE),
};
const unsigned int Focalized_xp4InputBindingCount =
    sizeof Focalized_xp4InputBindings / sizeof Focalized_xp4InputBindings[0];
