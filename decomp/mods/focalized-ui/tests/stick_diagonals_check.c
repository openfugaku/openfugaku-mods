/* input_profile_xp4.c with one body's bindings and facts: argv names the numbers of the focus stick's diagonals. */
#include <assert.h>
#include <stdlib.h>
#include "input_bindings_xp4.h"

int main(int argc, char **argv)
{
    struct Focal_Event event;
    unsigned int key, phase;
    int index;
    for (key = 0; key < 0x10000u; ++key) {
        int wanted = 0;
        for (index = 1; index < argc; ++index) wanted |= strtoul(argv[index], 0, 0) == key;
        assert(Focalized_inputStickDiagonal(key) == wanted);
        for (phase = 0; wanted && phase < 0x100u; ++phase) assert(!Focalized_inputEvent(key, phase, &event));
        assert(!wanted || Focalized_inputOnlyMoves(key, X70_MENU_KEY_PRESS));
    }
    assert(Focalized_inputOnlyMoves(XP4_KEY_MENU_OK, X70_MENU_KEY_PRESS));
    for (key = 0; key < Focalized_xp4InputBindingCount; ++key) { /* the half-press and PLAY are stock's at any time */
        const struct xp4_input_binding *binding = &Focalized_xp4InputBindings[key];
        if (binding->kind == FOCAL_KEY && (binding->app_key == FOCALIZED_KEY_CAPTURE || binding->app_key == FOCALIZED_KEY_PLAYBACK))
            assert(!Focalized_inputOnlyMoves(binding->key, binding->phase));
    }
    return 0;
}
