/* Selected native Fn key policy and typed persisted field projection. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_qfn.h"
#include "x70_qfn_backend.h"
#include "x70_function_slots.h"
#include "qfn_native_target.h"
#include "native_state_target.h"
#include <stddef.h>

X70_SHARED int x70_qfn_native_input_status;
#define FIELD_OFFSET(index, field) __builtin_offsetof(settings_controls_function_t, field),
static const unsigned short field_offsets[QFN_NATIVE_FN_BUTTONS] = {
    QFN_NATIVE_FUNCTION_FIELDS(FIELD_OFFSET)
};
#undef FIELD_OFFSET

static void native_inputs_init(void)
{
    x70_qfn_native_input_status = x70_qfn_function_slots_register(field_offsets, QFN_NATIVE_FN_BUTTONS);
    if (!x70_qfn_native_input_status) x70_qfn_reload_assignments();
}
FM_ON(FM_BootSettings, native_inputs_init);

int x70_qfn_native_button(unsigned int key)
{
    /* The target's stock helper maps its own physical keys to selectors.
     * Directional routing belongs to the keys, not X70's selector ordinals.
     * Despite its decomp name, ui_key_is_function_assigned is true while
     * SELECTOR BUTTON SETTING gives a selector key to the focus area: stock
     * then moves the area instead of running the key's Fn function
     * (ui_u_route_record_option529). */
    int button = ui_setting_code_to_table_value((int)key);
    if ((key == QFN_NATIVE_KEY_UP || key == QFN_NATIVE_KEY_DOWN ||
         key == QFN_NATIVE_KEY_LEFT || key == QFN_NATIVE_KEY_RIGHT) &&
        ui_key_is_function_assigned(key)) return -1;
    return button >= 0 && button < QFN_NATIVE_FN_BUTTONS ? button : -1;
}
