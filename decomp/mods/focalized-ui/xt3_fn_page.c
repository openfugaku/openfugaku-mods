/* A function button set to a setting Focal shows on its live picker (FILM SIMULATION, WHITE BALANCE) opens that
 * picker instead of stock's list, which lacks a mod's values (the added films). The menu stack shows such a view
 * alone; a plain list it shows only over a page, so those buttons keep stock's chooser.
 *
 * Stock's fn_open_chooser picks the chooser table for the button's function and the camera's state, and asks for it
 * with fn_record_menu_open(table key). The chooser's property is the one the menu's row of the same setting opens, so
 * the row is found by it. Anything Focal has no list for, or cannot show now, stays stock's. */
#include "fm_hook.h"
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include <stdint.h>

extern char fn_open_chooser[];
extern struct menu_table *menu_table_by_key(unsigned int key);
/* xt3_menu_tree.c, xt3_root.c */
extern int Focalized_xt3TreeOpenValue(unsigned int property);
extern int Focalized_xt3RootOpenMenu(void);
extern void Focalized_xt3TreeOpenNowhere(void);

enum { FN_OPEN_CHOOSER_BYTES = 0x3a0 }; /* up to its literals */

int Focalized_xt3FnChooser(unsigned int *args);
int Focalized_xt3FnChooser(unsigned int *args)
{
    const unsigned int caller = args[-1] - (unsigned int)(uintptr_t)fn_open_chooser;
    const struct menu_table *chooser;
    if (caller >= FN_OPEN_CHOOSER_BYTES || !(chooser = menu_table_by_key(args[0])) || !chooser->property) return 0;
    if (!Focalized_xt3TreeOpenValue(chooser->property)) return 0;
    if (!Focalized_xt3RootOpenMenu()) {
        Focalized_xt3TreeOpenNowhere();
        return 0;
    }
    args[0] = 0;
    return 1;
}
FM_HOOK_ENTRY_ARGS(fn_record_menu_open, Focalized_xt3FnChooser);
