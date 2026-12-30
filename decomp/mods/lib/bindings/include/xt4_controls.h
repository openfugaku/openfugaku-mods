/* lib/bindings on the X-T4 2.12 (xt4-212): the body's control model.
 *
 * Evidence is static unless a line says otherwise: the UI event names are the key-name switch of the firmware's
 * input logger (decompile.c:32270-32700: "KEY_FUNCTION" 0x21, "KEY_FUNCTION3..5" 0x37..0x39, "KEY_CMD2_LEFT/RIGHT"
 * 0x43/0x44, "KEY_CMDL_*" 0x24..0x26, "KEY_Q" 0x2b, "KEY_8DIR_*" 0x3a..0x42); the Fn2 and AE/AF event codes
 * (0x203d, 0x2023..0x2026) are the notification codes of the stock Fn dispatch. The pins are the emulator's
 * (private/xt4-emulator-2026-11-29, apply_xt4_inputs.py): Fn1 GPIO 0.14, Fn2 6.1, rear dial push 0.13, front dial
 * push 9.7, Q 7.14. Seen on the emulator by a key filter (private/xe4-build10-2026-12-01/emu/controls, 2026-12-02):
 * Fn1 -> 0x21, Fn2 -> 0x203d, the front command dial -> 0x43 / 0x44, the rear command dial -> 0x25 / 0x26. A button
 * press shorter than about 40M emulated instructions is lost (12M is), as is the first key after the boot.
 *
 * | X70 / schema control      | X-T4 input                      | UI code            | here                       |
 * |---------------------------|---------------------------------|--------------------|----------------------------|
 * | command_control           | front command dial              | 0x43 / 0x44 CMD2   | bound (a mod setting steps) |
 * | fn1_button                | Fn1 (top plate)                 | 0x21 FUNCTION      | bound; DEFAULT keeps stock  |
 * | (no schema row)           | Fn2 (front)                     | 0x203d             | stock (FUNCTION (Fn) list)  |
 * | (no schema row)           | T-Fn touch gestures             | 0x37 / 0x38 / 0x39 | stock (FUNCTION (Fn) list)  |
 * | (stock)                   | rear command dial and push      | 0x25 / 0x26, 0x24  | stock                       |
 * | (stock)                   | front dial push                 | 0x201f             | stock                       |
 * | (stock)                   | AE-L, AF-L, AF-ON               | 0x2023, 0x2024,    | stock (Fn list owns them)   |
 * |                           |                                 | 0x2012 / 0x2026    |                             |
 * | (stock)                   | Q                               | 0x2b               | stock                       |
 * | (stock)                   | focus stick, push               | 0x3a..0x41, 0x42   | stock                       |
 * The X-T4 has no DRIVE button (a dial) and no control ring; DRIVE keeps its own 0x11 for the drive dial. Every
 * button that has a native FUNCTION (Fn) SETTING slot has one owner: FN1 here is bindable only because a binding takes
 * the event first (as on the X-T20, xpp/README.md) and DEFAULT hands it back; a mod action normally reaches Fn1 through
 * the Fn assignment list (lib/menu's fn_action items), not through this table.
 */
#ifndef XPP_BINDINGS_XT4_CONTROLS_H
#define XPP_BINDINGS_XT4_CONTROLS_H
#include "bindings_xp4.h"

/* UI event codes as the lib/menu key filters receive them. */
enum {
    XT4_KEY_FN1 = 0x21,                 /* KEY_FUNCTION */
    XT4_KEY_COMMAND_LEFT = 0x43,        /* KEY_CMD2_LEFT: the front dial, one detent: the next value */
    XT4_KEY_COMMAND_RIGHT = 0x44,       /* KEY_CMD2_RIGHT: the previous value */
};

#endif
