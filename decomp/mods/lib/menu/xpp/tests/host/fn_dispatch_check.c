/* The fn_function_value hook of function_dispatch.c against a made-up engine. */
#include <assert.h>
#include "xpp_menu_entries.h"

enum { FUNC1 = 0x1cc };
static unsigned int task, rec, owned;
unsigned int dispatch_current_task(void) { return task; }
int x70_menu_rec_without_active_menu(void) { return (int)rec; }
unsigned int fn_index_property(unsigned int index) { return FUNC1 + index; }
int xpp_menu_fn_press_owned(unsigned int property) { return (int)(owned >> (property - FUNC1) & 1); }
int fn_function_value_hook(unsigned int *args);

static int answered(unsigned int slot)
{
    unsigned int args[4] = {slot, 0, 0, 0};
    int taken = fn_function_value_hook(args);
    assert(args[0] == (taken ? XPP_FN_DISPATCH_ORDINARY_VALUE : slot));
    return taken;
}

int main(void)
{
    unsigned int slot;
    task = FM_CAMERA_UI_TASK, rec = 1, owned = 1u << 0 | 1u << 5;
    for (slot = 0; slot < 32; ++slot)
        assert(answered(slot) == (slot == 0 || slot == 5));
    rec = 0;                                    /* a menu is open: the stored function, as stock shows it */
    assert(!answered(0));
    rec = 1, task = FM_CAMERA_UI_TASK + 1;
    assert(!answered(0));
    return 0;
}
