/* xt3_q_button.h with one body's facts, over a made-up stock and lib/menu. */
#include <assert.h>
#include "xt3_q_button.h"

volatile unsigned char ui_mode;
static unsigned int stored, reads;
static int owner;

unsigned int fn_function_value(unsigned int index)
{
    assert(index == FOCAL_XP4_FN_INDEX_Q);
    ++reads;
    return stored;
}

int xpp_menu_fn_index_owner(unsigned int index)
{
    assert(index == FOCAL_XP4_FN_INDEX_Q);
    ++reads;
    return owner;
}

int main(void)
{
    const int listed = FOCAL_XP4_FN_INDEX_Q != FOCALIZED_FN_NOT_LISTED;
    ui_mode = 3;
    for (stored = 0; stored < 0x100; ++stored) {
        const int quick = !listed || stored == FOCAL_XP4_FN_QUICK_MENU;
        owner = -1;
        assert(Focalized_xt3QKeyIsQuickMenu() == quick);
        owner = 0;                                  /* a mod's row, whatever function stock still stores */
        assert(Focalized_xt3QKeyIsQuickMenu() == !listed);
    }
    assert(!reads == !listed);                      /* a body without Q in its list asks stock nothing */
    /* The start, playback: as before the button could be asked about. */
    reads = 0;
    stored = FOCAL_XP4_FN_QUICK_MENU + 1u;
    for (ui_mode = 0; ui_mode < 16; ++ui_mode)
        if (ui_mode != 3) assert(Focalized_xt3QKeyIsQuickMenu());
    assert(!reads);
    return 0;
}
