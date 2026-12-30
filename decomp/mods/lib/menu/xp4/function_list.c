/* The X-T3's FUNCTION (Fn) SETTING button list draws each button's icon in the UILIB overlay
 * function fn_list_icon_read (0x340808c): the button's FUNCx property (0x2dc + Fn index - 1),
 * setp_get(property, 0) at fn_list_icon_setp_get_call (0x340812c), conv_lookup(0x2dc, value, 1, 0)
 * to the row key, then word 1 of that row's record in SETUP_FUNC_SET_TBL (table 0xcb), which
 * holds the engine's rows. The callers pass word 2 (word 1 of the record) from 0x3513fb8 and
 * 0x3514214. The engine keeps the stock FUNCx value of a button an entry owns, so the list would
 * show that value's icon; this site asks the engine first.
 *
 * A long branch replaces the setp_get call and the `mov r3, #0` after it. For a button an entry
 * owns, the thunk resumes after the conv_lookup call (+0x18) with the entry's row key in r0, so
 * the record lookup returns the entry's Fn icon. Every other button runs the stock setp_get and
 * resumes at +8, where stock moves the value on to conv_lookup. */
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
        "bl setp_get\n"
        "mov r3, #0\n"
        FM_RESUME_AT(fn_list_icon_setp_get_call, 8));
}
FM_HOOK_LONG_BRANCH(fn_list_icon_setp_get_call, fn_list_icon_setp_get_call_thunk);
