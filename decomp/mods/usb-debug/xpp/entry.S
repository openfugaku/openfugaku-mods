/* XPP: the Fn IMAGE SIZE branch's first instruction is replaced by a
 * branch here (debug.c). The branch body is bypassed, so the stock IMAGE SIZE
 * request never runs: the thunk runs the toggle and resumes the native handler
 * at its return with r4 = 0, the native zero result of that action.
 *
 * push {r0-r3, r12, lr} keeps sp 8-byte aligned for the AAPCS call and restores
 * the caller's argument and ip registers. r4-r11 belong to the C function,
 * which preserves them; r4 receives the zero result afterwards. */
    .syntax unified
    .arm
    .text

    .global usb_debug_xt20_entry
    .type usb_debug_xt20_entry, %function
usb_debug_xt20_entry:
    push {r0, r1, r2, r3, r12, lr}
    bl usb_debug_xt20_toggle
    pop {r0, r1, r2, r3, r12, lr}
    mov r4, #0
    b xt20_usb_debug_fn_return
    .size usb_debug_xt20_entry, . - usb_debug_xt20_entry
