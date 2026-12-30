/* lib/bindings on the X-T30 2.01 (xt30-201): the body's control model.
 *
 * The two bound controls are the front command dial (command_control) and the Fn1 button (fn1_button), the same as
 * the X-T4 2.12 backend; only the key codes differ. The verified input path, all on this firmware:
 *
 * 1. Physical control to key vocabulary. The FUJIMOD body record (catalog/bodies/xt30/controls.json) gives
 *    fn1_button press -> debug key "FUNCTION"; the front command dial rotates as the second command dial, whose
 *    keys the firmware names "CMD2_L"/"CMD2_R". The firmware's key vocabulary table, read by
 *    tools.bringup.locators.remote_menu.checked_keys("xt30-201") (table 0x0219fd64, states 0x0219fd1c, lookup
 *    0x01ea5860, callback 0x01ea58bc), maps FUNCTION -> event 0x20, CMD2_L -> 0x3d and CMD2_R -> 0x3e.
 *
 * 2. Event code to key name. The input logger's key-name switch 0x00f3f3a8 compares that event code and returns
 *    the KEY_* string: cmp r0,#0x20 at 0x00f3f4a8 branches to 0x00f41000, which loads 0x0130111c "KEY_FUNCTION";
 *    cmp r0,#0x3d at 0x00f3f590 branches to 0x00f4115c, loading 0x0130169c "KEY_CMD2_LEFT"; cmp r0,#0x3e at
 *    0x00f3f598 branches to 0x00f41168, loading 0x013016b4 "KEY_CMD2_RIGHT". (tools/arm_corpus.py --firmware
 *    xt30-201 function 0x00f3f3a8 --asm.)
 *
 * 3. Key name to lib/menu filter. The X-Processor 4 menu input (lib/menu/xpp/input.c) passes the same numeric event
 *    code through xpp_menu_input to lib/input's FM_Input_keyFilterDispatch, so the filter receives 0x20 / 0x3d / 0x3e. The
 *    codes below are those filter codes.
 *
 * The X-T4's Fn1 0x21 is "KEY_EVF_OVF" here, and its front dial 0x43/0x44 are "KEY_OIS"/"KEY_IRIS_AUTO"; that is why
 * the shared implementation selects this key map by body. */
#ifndef XPP_BINDINGS_XT30_CONTROLS_H
#define XPP_BINDINGS_XT30_CONTROLS_H
#include "bindings_xp4.h"

/* UI event codes as the lib/menu key filters receive them. */
enum {
    XT30_KEY_FN1 = 0x20,                /* KEY_FUNCTION */
    XT30_KEY_COMMAND_LEFT = 0x3d,       /* KEY_CMD2_LEFT: the front dial, one detent: the next value */
    XT30_KEY_COMMAND_RIGHT = 0x3e,      /* KEY_CMD2_RIGHT: the previous value */
};

#endif
