/* stock-routines Cortex-R4 and X-Processor 4 provider: a hardware fast path for stock __aeabi_uldivmod
 * (0x00bd7630, unsigned 64-bit divide with remainder).
 *
 * Stock divides 64-bit values with __udivdi3, which loops over the kernel's
 * shift-subtract 32-bit __aeabi_uidiv. In settled live view that is about
 * 164,000 64-bit divides per second at about 300 instructions each, most of
 * them per-frame AE work. The 32-bit
 * helper itself lives in the kernel unit, which mods cannot patch.
 *
 * When numerator and divisor both fit in 32 bits and the divisor is not 0,
 * the quotient and remainder come from one Thumb UDIV and an MLS. Cortex-R4
 * has UDIV in Thumb state only, and the X70 boot ROM's own helpers at
 * 0x800022cc and 0x800022d2 are the same Thumb sequences. Every other input,
 * including a zero divisor, re-executes the replaced instruction and
 * continues in stock, so results match stock everywhere.
 *
 * Stock callers reach the helper with an ARM `bl`, so the thunk enters in ARM
 * state, switches to Thumb for the divide, and `bx lr` returns to the ARM
 * caller. UDIV is encoded with .inst.w: the build's armv7-a profile has no
 * Thumb UDIV, and an R-profile object cannot link with it. The fast path
 * writes only the result registers r0-r3 and ip, which the stock path also
 * clobbers.
 *
 * X-Processor Pro (XPP_TARGET, the X-T20 2.11 kernel copy): Cortex-A7 divides
 * in ARM state, so that path needs no state switch. The SD card mod region
 * lies more than 32 MiB from the kernel unit, beyond an ARM branch, so the
 * hook replaces the first two stock words (cmp r3, #0 and cmpeq r2, #0) with
 * `ldr pc, [pc, #-4]` and the thunk's address. Inputs the thunk does not take
 * replay both words and continue at +8, where stock's only flag reader is a
 * `bne` on Z.
 *
 * On the X-T20 the AE worker calc1 makes most live-view calls, and many have
 * a 64-bit numerator (products divided by 100 in the condition loop), so the
 * thunk also takes a 64-bit numerator over a 32-bit divisor that is a power of
 * two, 100 or 3100: together about 95% of live-view calls (stock emulator
 * census, 2026-12-09). Those two constant paths save r4-r6 and lr on the
 * caller's stack (16 bytes); the entry is called from thread code only. */
#include "x70mod.h"

    .syntax unified
    .arm
    .text
    fm_hook_insn stock_aeabi_uldivmod, FM_hardwareDivide64, 0xe3530000    /* cmp r3, #0 */

    .align 2
    .global FM_hardwareDivide64
    .type FM_hardwareDivide64, %function
FM_hardwareDivide64:
    orr ip, r1, r3              /* numerator and divisor high words */
    cmp ip, #0
    bne 1f
    cmp r2, #0
    beq 1f
    add ip, pc, #1              /* pc reads 8 ahead: the Thumb code below */
    bx ip
    .thumb
    .inst.w (0xfbb0 << 16) | 0xf1f2  /* udiv r1, r0, r2 */
    mls r2, r1, r2, r0          /* remainder low word */
    mov r0, r1                  /* quotient low word */
    movs r1, #0                 /* quotient high word */
    movs r3, #0                 /* remainder high word */
    bx lr
    .arm
    .align 2
1:  cmp r3, #0                  /* the replaced instruction */
    b stock_aeabi_uldivmod+4
    .size FM_hardwareDivide64, . - FM_hardwareDivide64

    .align 2
    .global FM_StockRoutines_divideReplaced
    .type FM_StockRoutines_divideReplaced, %function
FM_StockRoutines_divideReplaced:
    mov r0, #1
    bx lr
    .size FM_StockRoutines_divideReplaced, . - FM_StockRoutines_divideReplaced
