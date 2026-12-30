/* Stock reads the stored function before it updates the current Fn index or
 * asks fn_button_press, and handles some values (AE/AF locks, the Fn button's
 * default) itself. A button a mod entry owns must take the ordinary Fn path;
 * the existing press hook then runs its action or opens its chooser.
 * No native FUNC field is changed. */
#include "fm_hook.h"
#include "xpp_menu_entries.h"
#include "x70_menu.h"

extern unsigned int fn_index_property(unsigned int index);
extern unsigned int dispatch_current_task(void);

int fn_function_value_hook(unsigned int *args)
{
    /* Preserve other calls, including menu
     * access and unowned slots, through the stock body. */
    if (args[0] >= XPP_FN_DISPATCH_SLOTS || dispatch_current_task() != FM_CAMERA_UI_TASK ||
        !x70_menu_rec_without_active_menu() ||
        !xpp_menu_fn_press_owned(fn_index_property(args[0]))) return 0;
    args[0] = XPP_FN_DISPATCH_ORDINARY_VALUE; /* Native IMAGE SIZE: ordinary, non-priority Fn dispatch. */
    return 1;
}
FM_HOOK_ENTRY_ARGS(fn_function_value, fn_function_value_hook);
