/* stock-routines X-Processor Pro provider: a hardware fast path for stock __aeabi_uldivmod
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
    fm_hook_long_branch stock_aeabi_uldivmod, FM_hardwareDivide64, 0xe3530000, 0x03520000

    .align 2
    .global FM_hardwareDivide64
    .type FM_hardwareDivide64, %function
FM_hardwareDivide64:
    /* Every case is one branch from here and leaves without a call (bx lr,
     * pop {..., pc} or the ldr pc into stock), so the audit's static entry
     * classifier sees this as the register leaf it is. */
    cmp r3, #0                  /* divisor high word */
    bne 9f                      /* 64-bit divisor: stock */
    cmp r2, #0
    beq 9f                      /* zero divisor: stock */
    cmp r1, #0
    beq 1f                      /* 32-bit numerator */
    sub ip, r2, #1
    tst r2, ip
    beq 2f                      /* 64-bit numerator, divisor 2^k */
    cmp r2, #100
    beq 4f
    movw ip, #3100
    cmp r2, ip
    beq 5f
9:  cmp r3, #0                  /* the two replaced instructions */
    cmpeq r2, #0
    ldr pc, [pc, #-4]
    .word stock_aeabi_uldivmod + 8

1:  udiv ip, r0, r2             /* 32-bit numerator and divisor */
    mls r2, ip, r2, r0          /* remainder low word; r1 and r3 are already 0 */
    mov r0, ip
    bx lr

2:  clz ip, r2                  /* 64-bit numerator over 2^k */
    rsb ip, ip, #31             /* k */
    sub r3, r2, #1
    and r2, r0, r3              /* remainder: the low k bits */
    rsb r3, ip, #32             /* register shifts of 32 give 0 (k = 0) */
    lsl r3, r1, r3
    lsr r0, r0, ip
    orr r0, r0, r3
    lsr r1, r1, ip
    mov r3, #0
    bx lr

    /* Divisors 100 and 3100 with a 64-bit numerator: Arm GNU 13.2 -O2
     * -mcpu=cortex-a7 code for `n / 100` and `n / 3100` (exact for every
     * 64-bit n), then remainder = n - quotient * divisor. */
4:  push {r4, r5, r6, lr}
    mov r4, r0
    mov r5, r1
    lsr r2, r0, #20
    orr r2, r2, r1, lsl #12
    ubfx r3, r0, #0, #20
    ubfx r2, r2, #0, #20
    ubfx ip, r1, #8, #20
    add r3, r3, r2
    movw r2, #34079
    add r3, r3, ip
    add r3, r3, r1, lsr #28
    movt r2, #20971
    umull ip, r2, r2, r3
    mov ip, #25
    lsr r2, r2, #3
    mls r3, ip, r2, r3
    movw r2, #10485
    movw ip, #23593
    subs r0, r0, r3
    movt r2, #36700
    movt ip, #49807
    sbc r3, r1, #0
    mul r1, r2, r0
    mla r1, ip, r3, r1
    umull r0, r2, r0, ip
    add r1, r1, r2
    lsr r0, r0, #2
    orr r0, r0, r1, lsl #30
    lsr r1, r1, #2
    mov ip, #100
    umull r2, r3, r0, ip        /* quotient * divisor */
    mla r3, r1, ip, r3
    subs r2, r4, r2             /* remainder */
    sbc r3, r5, r3
    pop {r4, r5, r6, pc}

5:  push {r4, r5, r6, lr}
    mov r4, r0
    mov r5, r1
    lsr r2, r0, #20
    orr r2, r2, r1, lsl #12
    ubfx r3, r0, #0, #20
    ubfx r2, r2, #0, #20
    ubfx ip, r1, #8, #20
    add r3, r3, r2
    movw r2, #5413
    add r3, r3, ip
    add r3, r3, r1, lsr #28
    movt r2, #21056
    umull ip, r2, r2, r3
    movw ip, #775
    sub r6, r3, r2
    add r2, r2, r6, lsr #1
    lsr r2, r2, #9
    mls r3, ip, r2, r3
    movw r2, #46847
    movw ip, #64183
    subs r0, r0, r3
    movt r2, #28666
    movt ip, #43887
    sbc r3, r1, #0
    mul r1, r2, r0
    mla r1, ip, r3, r1
    umull r0, r2, r0, ip
    add r1, r1, r2
    lsr r0, r0, #2
    orr r0, r0, r1, lsl #30
    lsr r1, r1, #2
    movw ip, #3100
    umull r2, r3, r0, ip        /* quotient * divisor */
    mla r3, r1, ip, r3
    subs r2, r4, r2             /* remainder */
    sbc r3, r5, r3
    pop {r4, r5, r6, pc}
    .size FM_hardwareDivide64, . - FM_hardwareDivide64

    .align 2
    .global FM_StockRoutines_divideReplaced
    .type FM_StockRoutines_divideReplaced, %function
FM_StockRoutines_divideReplaced:
    mov r0, #1
    bx lr
    .size FM_StockRoutines_divideReplaced, . - FM_StockRoutines_divideReplaced
