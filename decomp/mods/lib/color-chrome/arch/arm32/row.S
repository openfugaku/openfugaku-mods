/* One raster row of Color Chrome / FX Blue (ARMv7-R, ARM state).
 *
 *   void x70_chrome_row(unsigned int *pairs, unsigned int count,
 *                       const unsigned int *map, const unsigned int *gates)
 *
 * For each packed Y0 Y1 Cb Cr word, at i = (Cr >> 1) << 7 | Cb >> 1:
 * w = map[i] = M | M << 8 | e << 16 with e = Dc | Db << 8; skip when e is 0.
 * Else E = Dc | Db << 16 and, for each Y, d = (smuad(E, gates[max(0, Y - M)])
 * + 128) >> 8 with gates[x] = Gc | Gb << 16, Y = max(0, Y - d). Same
 * arithmetic as law.py's integer model. Both lumas at once through UQSUB8:
 * Y - w (bytes 0, 1: Y - M), then Y - min(d, 255), which clips to 0 the same
 * as Y - d.
 *
 * Pairs go two at a time, interleaved for the Cortex-R4's load and multiply
 * latencies, and a group skips only when both e are 0: a pair with e = 0
 * gets d = 0 and stores its word unchanged. An odd count's first pair runs
 * alone. Eight pairs per iteration, one preload per 32-byte line; a row's
 * remaining count % 8 pairs enter the first iteration part way. 42
 * instructions per written group and 13 per skipped one, plus 3 per eight
 * pairs. */
    .syntax unified
    .arm
    .text

    .macro pair
    ldr     r4, [r0], #4
    ubfx    r10, r4, #17, #7        @ Cb >> 1
    lsr     r5, r4, #25             @ Cr >> 1
    orr     r10, r10, r5, lsl #7    @ i
    ldr     r6, [r2, r10, lsl #2]   @ w
    lsrs    r5, r6, #16             @ e
    beq     5f
    orr     r5, r5, r5, lsl #8
    uxtb16  r5, r5                  @ E
    uqsub8  r11, r4, r6             @ bytes 0, 1: max(0, Y - M)
    uxtb    r7, r11
    ubfx    r8, r11, #8, #8
    ldr     r7, [r3, r7, lsl #2]
    ldr     r8, [r3, r8, lsl #2]
    smlad   r7, r5, r7, lr
    smlad   r8, r5, r8, lr
    usat    r7, #8, r7, asr #8      @ min(d, 255)
    usat    r8, #8, r8, asr #8
    orr     r7, r7, r8, lsl #8
    uqsub8  r4, r4, r7              @ chroma bytes minus 0
    str     r4, [r0, #-4]
5:
    .endm

    .macro group
    ldr     r5, [r0, #4]
    ldr     r4, [r0], #8
    ubfx    r7, r5, #17, #7         @ Cb >> 1
    lsr     r9, r5, #25             @ Cr >> 1
    ubfx    r6, r4, #17, #7
    lsr     r8, r4, #25
    orr     r7, r7, r9, lsl #7      @ i
    orr     r6, r6, r8, lsl #7
    ldr     r7, [r2, r7, lsl #2]    @ w
    ldr     r6, [r2, r6, lsl #2]
    lsr     r9, r7, #16             @ e
    orrs    r8, r9, r6, lsr #16
    beq     9f
    uqsub8  r11, r5, r7             @ bytes 0, 1: max(0, Y - M)
    uqsub8  r10, r4, r6
    lsr     r8, r6, #16
    uxtb    r7, r11
    ubfx    r11, r11, #8, #8
    uxtb    r6, r10
    ubfx    r10, r10, #8, #8
    ldr     r7, [r3, r7, lsl #2]
    orr     r9, r9, r9, lsl #8
    ldr     r11, [r3, r11, lsl #2]
    orr     r8, r8, r8, lsl #8
    ldr     r6, [r3, r6, lsl #2]
    uxtb16  r9, r9                  @ E
    ldr     r10, [r3, r10, lsl #2]
    uxtb16  r8, r8
    smlad   r7, r9, r7, lr
    smlad   r11, r9, r11, lr
    smlad   r6, r8, r6, lr
    smlad   r10, r8, r10, lr
    usat    r7, #8, r7, asr #8      @ min(d, 255)
    usat    r11, #8, r11, asr #8
    usat    r6, #8, r6, asr #8
    usat    r10, #8, r10, asr #8
    orr     r7, r7, r11, lsl #8
    orr     r6, r6, r10, lsl #8
    uqsub8  r5, r5, r7
    uqsub8  r4, r4, r6
    str     r5, [r0, #-4]
    str     r4, [r0, #-8]
9:
    .endm

    .global x70_chrome_row
    .type x70_chrome_row, %function
x70_chrome_row:
    push    {r4-r11, lr}
    mov     lr, #128                @ the rounding, SMLAD's accumulator
    tst     r1, #1
    beq     0f
    pair
0:  ands    r12, r1, #6             @ the even rest's count % 8
    lsr     r1, r1, #3              @ whole iterations
    beq     1f
    rsb     r12, r12, #8            @ pairs the first iteration skips
    mov     r5, #(6f - 3f) / 2
    mul     r5, r12, r5
    add     r1, r1, #1
    adr     r12, 3f
    add     pc, r12, r5
1:  cmp     r1, #0
    beq     4f
2:  pld     [r0, #128]              @ four lines ahead
3:  group
6:  group
    group
    group
    subs    r1, r1, #1
    bne     2b
4:  pop     {r4-r11, pc}
    .size x70_chrome_row, . - x70_chrome_row

/*   void x70_chrome_row_dense(unsigned int *pairs, unsigned int count,
 *                             const unsigned int *map, const unsigned int *gates)
 *
 * The same row, count > 8, for settings where nearly every pair is written:
 * no skip test. A pair with w = 0 gets x = Y, E = 0 and d = 0, so its word
 * is stored unchanged. Software-pipelined one pair deep: each step looks up
 * pair n + 1's map word and gate inputs (fetch) while it finishes pair n
 * (finish), in two register sets that swap every step. Eight steps per
 * iteration, one preload per 32-byte line, over (count - 1) / 8 iterations;
 * the last fetch reads the next pair without storing it, and x70_chrome_row
 * does the remaining 1 to 8 pairs. 21 instructions per pair plus 3 per eight
 * pairs. */
    .macro fetch p, e, x0, x1
    ldr     \p, [r0], #4
    ubfx    \x0, \p, #17, #7        @ Cb >> 1
    lsr     \x1, \p, #25            @ Cr >> 1
    orr     \x0, \x0, \x1, lsl #7   @ i
    ldr     \x0, [r2, \x0, lsl #2]  @ w
    uqsub8  \x1, \p, \x0            @ bytes 0, 1: max(0, Y - M)
    lsr     \e, \x0, #16            @ e
    orr     \e, \e, \e, lsl #8
    uxtb16  \e, \e                  @ E
    uxtb    \x0, \x1
    ubfx    \x1, \x1, #8, #8
    .endm

    @ finish pair n (set b) and fetch pair n + 1 (set a), interleaved
    .macro step bp, be, bx0, bx1, ap, ae, ax0, ax1
    ldr     \ap, [r0], #4
    ldr     \bx0, [r3, \bx0, lsl #2]
    ldr     \bx1, [r3, \bx1, lsl #2]
    ubfx    \ax0, \ap, #17, #7
    lsr     \ax1, \ap, #25
    smlad   \bx0, \be, \bx0, lr
    orr     \ax0, \ax0, \ax1, lsl #7
    smlad   \bx1, \be, \bx1, lr
    ldr     \ax0, [r2, \ax0, lsl #2]
    usat    \bx0, #8, \bx0, asr #8  @ min(d, 255)
    usat    \bx1, #8, \bx1, asr #8
    uqsub8  \ax1, \ap, \ax0
    lsr     \ae, \ax0, #16
    orr     \bx0, \bx0, \bx1, lsl #8
    orr     \ae, \ae, \ae, lsl #8
    uxtb16  \ae, \ae
    uqsub8  \bp, \bp, \bx0
    str     \bp, [r0, #-8]
    uxtb    \ax0, \ax1
    ubfx    \ax1, \ax1, #8, #8
    .endm

    .global x70_chrome_row_dense
    .type x70_chrome_row_dense, %function
x70_chrome_row_dense:
    push    {r4-r11, lr}
    mov     lr, #128
    sub     r1, r1, #1
    and     r12, r1, #7
    lsr     r1, r1, #3              @ iterations
    fetch   r4, r5, r6, r7
7:  pld     [r0, #128]
    step    r4, r5, r6, r7, r8, r9, r10, r11
    step    r8, r9, r10, r11, r4, r5, r6, r7
    step    r4, r5, r6, r7, r8, r9, r10, r11
    step    r8, r9, r10, r11, r4, r5, r6, r7
    step    r4, r5, r6, r7, r8, r9, r10, r11
    step    r8, r9, r10, r11, r4, r5, r6, r7
    step    r4, r5, r6, r7, r8, r9, r10, r11
    step    r8, r9, r10, r11, r4, r5, r6, r7
    subs    r1, r1, #1
    bne     7b
    sub     r0, r0, #4              @ the fetched pair, not stored
    add     r1, r12, #1
    pop     {r4-r11, lr}
    b       x70_chrome_row
    .size x70_chrome_row_dense, . - x70_chrome_row_dense

    /* FM_CORE1_CODE (fm_mod_declarations.h): x70_chrome_rows calls both on core 1. */
    .pushsection .x70mod.core1_code, "a", %progbits
    .word x70_chrome_row, x70_chrome_row_dense
    .popsection
