/* The X-T2's FUNCTION (Fn) SETTING button list (Fn1..Fn6, AE-L, AF-L, ...) draws each button's
 * icon through fn_list_icon_read (0x25075cc): the button's FUNCx property (0x1f3..0x1fb),
 * setp_get(property, 0) at fn_list_icon_setp_get_call (0x25076a4), conv_lookup(0x1f3, value, 1, 0)
 * to the row key at 0x25076b8, then menu_value_resource(0x80, 0x1f3, key, word) (0x25076cc): a word
 * of that row's record in SETUP_FUNC_SET_TBL, which holds the engine's rows. The engine keeps the
 * stock FUNCx value of a button an entry owns, so the list would show that value's icon; this site
 * asks the engine first, as xp4/function_list.c does on the X-T3.
 *
 * A long branch replaces the setp_get call and the `mov r1, r0` after it. For a button an entry
 * owns, the thunk resumes after the conv_lookup call (+0x18) with the entry's row key in r0; the
 * code there sets r1..r3 itself (r3 from r4, which the C call preserves), so the record lookup
 * returns the entry's Fn icon. Every other button runs the stock setp_get (out of branch reach of
 * the mod region, so through ip) and resumes at +8, where stock moves the value on to
 * conv_lookup. */
#include "x70mod.h"
#include "fm_hook.h"
#include "xpp_menu_entries.h"

extern char setp_get[];

FM_ARM32_THUNK __attribute__((used)) static void fn_list_icon_setp_get_call_thunk(void)
{
    __asm__ volatile(
        "push {r0, r1}\n"
        "bl xpp_menu_fn_list_key\n"
        "cmp r0, #0\n"
        "beq 1f\n"
        "add sp, sp, #8\n"
        FM_RESUME_AT(fn_list_icon_setp_get_call, 0x18)
        "1:\n"
        "pop {r0, r1}\n"
        "movw ip, #:lower16:setp_get\n"
        "movt ip, #:upper16:setp_get\n"
        "blx ip\n"
        "mov r1, r0\n"
        FM_RESUME_AT(fn_list_icon_setp_get_call, 8));
}
FM_HOOK_LONG_BRANCH(fn_list_icon_setp_get_call, fn_list_icon_setp_get_call_thunk);
