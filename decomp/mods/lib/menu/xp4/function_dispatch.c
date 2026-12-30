/* The X-T3's Fn press: after fn_button_press returns nonzero, fn_dispatch (0x1cdef64) reads the
 * button's stored function, fn_function_value(fn index) = setp_get(FUNCx property, 0), at
 * fn_dispatch_value_call (0x1cdef7c) and switches on it. Only some cases call fn_open_chooser
 * (0x1d32898); the others act directly (FACE DETECTION toggles face detection). The engine keeps
 * the stock FUNCx value of a button an entry owns, so without this site the press would run the
 * stock function's case instead of opening the entry's chooser.
 *
 * A long branch replaces the fn_function_value call and the `cpy r4, r0` after it. While an
 * entry owns the pressed button, the thunk answers IMAGE SIZE's value 0, whose case calls
 * fn_open_chooser (the engine's hook opens the entry's chooser); every other button runs the
 * stock call. Both resume at +8 with the value in r0 and r4, as stock does. */
#include "x70mod.h"
#include "fm_hook.h"
#include "xpp_menu_entries.h"

/* The value the thunk answers for an owned button: 0 (IMAGE SIZE) unless the target header names another. A target
 * whose IMAGE SIZE case does not always reach fn_open_chooser sets XPP_FN_OWNED_VALUE: on the X-Pro3 2.00 case 0
 * (0x1e85044) takes its own route while the finder is the OVF (byte 0x19c8ea6 == 2: 0x1ed337c(5), 0x1ecfef8(7 or
 * 8)), so the row's chooser never opened there and a stock screen did (owner's camera, 2026-12-12). Its value 3 is a
 * default case (0x1e865c0): the guard 0x1ed8398(3) answers 0 and it calls fn_open_chooser in every finder. */
#ifndef XPP_FN_OWNED_VALUE
#define XPP_FN_OWNED_VALUE 0
#endif
#define XPP_FN_TEXT2(x) #x
#define XPP_FN_TEXT(x) XPP_FN_TEXT2(x)

extern char fn_function_value[];

FM_ARM32_THUNK __attribute__((used)) static void fn_dispatch_value_call_thunk(void)
{
    __asm__ volatile(
        "push {r0, r1}\n"
        "bl xpp_menu_fn_dispatch_owned\n"
        "cmp r0, #0\n"
        "pop {r0, r1}\n"
        "beq 1f\n"
        "mov r0, #" XPP_FN_TEXT(XPP_FN_OWNED_VALUE) "\n"
        "b 2f\n"
        "1:\n"
        "bl fn_function_value\n"
        "2:\n"
        "mov r4, r0\n"
        FM_RESUME_AT(fn_dispatch_value_call, 8));
}
FM_HOOK_LONG_BRANCH(fn_dispatch_value_call, fn_dispatch_value_call_thunk);
