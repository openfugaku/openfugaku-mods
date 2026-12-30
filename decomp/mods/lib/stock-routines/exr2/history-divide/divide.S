/* adjustment_capture_weighted_history divides three
 * values by one configuration byte per cell, about 41,000 times per second of
 * live view, through the kernel's software __aeabi_uidiv.
 * Mods cannot patch the kernel unit, so these three calls come here instead:
 * one Thumb UDIV, as in ../divide.S. A zero divisor continues in stock, which
 * reports it. allow_raw: the kernel helper has no other stock name. Only the
 * wiring of a body with the function located selects this part. */
#include "x70mod.h"

    .syntax unified
    .arm
    .text

    /* Its 9th to 11th direct calls of the helper, the same three on every body. */
    fm_hook_call adjustment_capture_weighted_history, stock_aeabi_uidiv, 9, FM_hardwareDivide32
    fm_hook_call adjustment_capture_weighted_history, stock_aeabi_uidiv, 10, FM_hardwareDivide32
    fm_hook_call adjustment_capture_weighted_history, stock_aeabi_uidiv, 11, FM_hardwareDivide32

    .align 2
    .global FM_hardwareDivide32
    .type FM_hardwareDivide32, %function
FM_hardwareDivide32:
    cmp r1, #0
    beq stock_aeabi_uidiv
    mov ip, lr                  /* blx sets lr; the caller's return waits in ip */
    blx divide_thumb            /* a direct switch to Thumb: core-1 code jumps through no register */
    .size FM_hardwareDivide32, . - FM_hardwareDivide32
    .thumb
    .thumb_func
    .type divide_thumb, %function
divide_thumb:
    .inst.w 0xfbb0f0f1          /* udiv r0, r0, r1 */
    mov lr, ip
    bx lr
    .size divide_thumb, . - divide_thumb
    .arm

    /* FM_CORE1_CODE (fm_mod_declarations.h): stock computes the history on its
     * AE calculation task, on core 1 (decomp/mods/core1-stock-sites.json). It
     * touches registers only, and the build follows its one direct branch. */
    .pushsection .x70mod.core1_code, "a", %progbits
    .word FM_hardwareDivide32
    .popsection
