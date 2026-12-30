/* The X-T3 keeps no controls.function settings section: lib/menu's Fn assignment
 * persistence (xpp/function_assignments.c) maps the X-T20's buttons and is not built for
 * this body. A target with XPP_MENU_ASSIGN_PERSIST keeps the assignments by title instead
 * (lib/menu/xpp-assignments); on the others they last until power off. */
#include "x70mod.h"
#include "xpp_menu_entries.h"

void xpp_menu_fn_assignment_selected(unsigned int function_slot, const struct xpp_menu_item *item)
{
    (void)function_slot;
    (void)item;
}

void xpp_menu_fn_assignment_checkpoint(void) {}

void xpp_menu_fn_assignment_restore_checkpoint(unsigned int function_slot) { (void)function_slot; }

/* No assignment is kept by identity here. */
int xpp_menu_fn_assignment_saved(unsigned int function_slot) { (void)function_slot; return 0; }
