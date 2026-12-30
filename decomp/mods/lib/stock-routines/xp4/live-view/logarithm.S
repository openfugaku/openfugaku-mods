/* X-T30 2.01 and X-T3 5.11 form of ../../exr2/live-view/logarithm.S.
 *
 * s53c_logarithm32 (0x01ed9ef8) finds the input's top set bit with a shift
 * loop, one iteration per bit, tens of thousands of times per second of live
 * view. On this body the loop runs from 0x01ed9f14 to 0x01ed9f30 and ends at
 * 0x01ed9f34 with `cmp r3,#8`: r3 holds the exponent and r12 (ip) the previous
 * iteration's count, exponent-1. For inputs above 1 (0 and 1 leave through the
 * `bls` at 0x01ed9f10 before the site) CLZ gives the exponent in one
 * instruction, and the two following paths overwrite r2, so the thunk keeps
 * only r3 and ip and resumes at the stock compare. */
#include "x70mod.h"

    .syntax unified
    .arm
    .text

    fm_hook_insn s53c_logarithm32+0x1c, FM_logarithmExponent, 0xe1a02000    /* mov r2, r0 */

    .align 2
    .global FM_logarithmExponent
    .type FM_logarithmExponent, %function
FM_logarithmExponent:
    clz ip, r0
    rsb r3, ip, #31             /* exponent: index of the top set bit */
    sub ip, r3, #1              /* the loop invariant: exponent - 1 */
    b s53c_logarithm32+0x3c     /* resume at cmp r3, #8 */
    .size FM_logarithmExponent, . - FM_logarithmExponent

    .align 2
    .global FM_StockRoutines_liveViewReplaced
    .type FM_StockRoutines_liveViewReplaced, %function
FM_StockRoutines_liveViewReplaced:
    mov r0, #1
    bx lr
    .size FM_StockRoutines_liveViewReplaced, . - FM_StockRoutines_liveViewReplaced
