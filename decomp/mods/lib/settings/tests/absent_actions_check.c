/* Read over an existing value, the Fn button and Quick Menu settings keep every button the document leaves out, like
 * all other settings. An older parser reset those buttons to the default. */
#include "controls_function.h"
#include "controls_quick_menu.h"
#include <assert.h>

int main(void)
{
    static const char fn[] = "{\"fn2\":\"unset\"}", quick[] = "{\"16\":\"unset\"}";
    const x70_action_t action = x70_action_from_name("aspect_ratio");
    settings_controls_function_t fn_base, fn_out;
    settings_controls_quick_menu_t quick_base, quick_out;

    assert(action != X70_ACTION_UNSET);
    json_defaults_settings_controls_function(&fn_base);
    fn_base.fn1 = fn_base.fn2 = action;
    assert(!json_parse_settings_controls_function_onto(fn, sizeof fn - 1, &fn_base, &fn_out));
    assert(fn_out.fn1 == action && fn_out.fn2 == X70_ACTION_UNSET);

    json_defaults_settings_controls_quick_menu(&quick_base);
    quick_base.slot_1 = quick_base.slot_16 = action;
    assert(!json_parse_settings_controls_quick_menu_onto(quick, sizeof quick - 1, &quick_base, &quick_out));
    assert(quick_out.slot_1 == action && quick_out.slot_16 == X70_ACTION_UNSET);

    /* Without an existing value they have the default. */
    assert(!json_parse_settings_controls_function_with_len(fn, sizeof fn - 1, &fn_out) && fn_out.fn1 == X70_ACTION_UNSET);
    assert(!json_parse_settings_controls_quick_menu_with_len(quick, sizeof quick - 1, &quick_out));
    assert(quick_out.slot_1 == X70_ACTION_UNSET);
    return 0;
}
