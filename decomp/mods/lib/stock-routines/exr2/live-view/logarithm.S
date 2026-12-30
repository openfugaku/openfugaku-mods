/* s53c_logarithm32 finds the input's top set bit with a shift loop, one
 * iteration per bit, 55,000 times per second of live view. For inputs above
 * 1, CLZ gives the same exponent in one instruction. The loop's counter
 * scratch r3 is dead after it: both paths that follow overwrite it. */
#include "x70mod.h"

    .syntax unified
    .arm
    .text

    fm_hook_insn s53c_logarithm32+0x1c, FM_logarithmExponent, 0xe1a03000    /* cpy r3, r0 */

    .align 2
    .global FM_logarithmExponent
    .type FM_logarithmExponent, %function
FM_logarithmExponent:
    clz r3, r0
    rsb r2, r3, #31             /* exponent: index of the top set bit */
    b s53c_logarithm32+0x34     /* resume after the loop */
    .size FM_logarithmExponent, . - FM_logarithmExponent
