/* The function the Q button has on the X-Processor 4 bodies.
 *
 * FUNCTION (Fn) SETTING lists Q as one of its buttons and QUICK MENU as one of the functions, so Q can be given another
 * one. Stock's handlers for these buttons turn the key code into the list's row and the row into the button's index,
 * keep the index in ui_info_fn_index, and fn_button_press and the dispatch after it read the function with
 * fn_function_value(index). The target facts, each read from the body's own firmware:
 *
 *                 key 0x2b's row in stock's table, and its index               the functions in the factory settings, by index
 *   X-S10 3.11    row 3 (0x013fd5f0), index 2 (0x014e6d54)                     0x5e there (0x0170a799)
 *   X-T4 2.12     row 0xf (0x013d9628), index 0xd (0x014c4c20)                 0x5e there (0x01679da5)
 *   X-E4 2.01     row 1 (0x013db490), index 0 (0x014ba2f0)                     0x5e there (0x015ffa99)
 *
 * 0x5e is QUICK MENU: the code of that row in the X-T4's list, and on the X-S10 the function that opens stock's Quick
 * Menu (emulator, 2026-12-25, with the Focal page's keys off). The X-T3 5.11 lists neither Q nor QUICK MENU: its Q
 * always is the Quick Menu, and both facts are FOCALIZED_FN_NOT_LISTED. tests/test_xt3_q_button.py reads the tables. */
#ifndef FOCALIZED_XT3_Q_BUTTON_H
#define FOCALIZED_XT3_Q_BUTTON_H
#include "xpp_menu_entries.h"

enum { FOCALIZED_FN_NOT_LISTED = 0xff };

extern volatile unsigned char ui_mode;
extern unsigned int fn_function_value(unsigned int index);

/* Whether a press of Q in REC is one for the Quick Menu: 0 for any other function, NONE too, and for a mod's row, which
 * leaves the stored function as it was. Outside REC the key is not looked at. */
static inline int Focalized_xt3QKeyIsQuickMenu(void)
{
    return FOCAL_XP4_FN_INDEX_Q == FOCALIZED_FN_NOT_LISTED || ui_mode != 3u ||
        (fn_function_value(FOCAL_XP4_FN_INDEX_Q) == FOCAL_XP4_FN_QUICK_MENU &&
         xpp_menu_fn_index_owner(FOCAL_XP4_FN_INDEX_Q) < 0);
}
#endif
