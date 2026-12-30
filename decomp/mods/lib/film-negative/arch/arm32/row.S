/* One raster row of the color negative (ARMv7-R, ARM state).
 *
 *   void FM_Negative_row(unsigned int *pairs, unsigned int count,
 *                         const struct FM_Negative_chroma *chroma)
 *
 * For each packed Y0 Y1 Cb Cr word: R's row from chroma->cr[Cr], B's row
 * from chroma->cb[Cb], G's row from its Cr row plus its Cb offset; then for
 * each pixel the three entries at Y (8 bytes each: a = Y << 16 | Cb, c = Cr)
 * add up. Y0 = a0 >> 24, Y1 = a1 >> 24, Cb = bits 8..15 of a0 + a1, Cr =
 * bits 8..15 of the six c. Same arithmetic as negative.c and
 * model.negate_packed: 36 instructions per pair, no multiplies. */
    .syntax unified
    .arm
    .text

    .global FM_Negative_row
    .type FM_Negative_row, %function
FM_Negative_row:
    push    {r4-r11, lr}
    cmp     r1, #0
    beq     2f
    mov     lr, r2                  @ chroma rows: by Cr at 0, by Cb at 2048
    movw    r12, #0x7f8             @ a byte times 8
1:  pld     [r0, #128]              @ the row four lines ahead
    ldr     r2, [r0]
    and     r3, r12, r2, lsr #21    @ Cr * 8
    and     r4, r12, r2, lsr #13    @ Cb * 8
    add     r4, r4, #2048
    ldrd    r6, r7, [lr, r3]        @ r6 R's row, r7 G's Cr row
    ldrd    r8, r9, [lr, r4]        @ r8 B's row, r9 G's Cb offset (bytes)
    add     r9, r7, r9              @ G's row
    and     r3, r12, r2, lsl #3     @ Y0 * 8
    and     r2, r12, r2, lsr #5     @ Y1 * 8
    ldrd    r4, r5, [r6, r3]        @ R0: r4 a0, r5 c
    ldrd    r10, r11, [r6, r2]      @ R1: r10 a1
    add     r5, r5, r11
    ldrd    r6, r7, [r9, r3]        @ G0
    add     r4, r4, r6
    add     r5, r5, r7
    ldrd    r6, r7, [r9, r2]        @ G1
    add     r10, r10, r6
    add     r5, r5, r7
    ldrd    r6, r7, [r8, r3]        @ B0
    add     r4, r4, r6
    add     r5, r5, r7
    ldrd    r6, r7, [r8, r2]        @ B1
    add     r10, r10, r6
    add     r5, r5, r7
    add     r6, r4, r10             @ the pair's Cb in bits 8..15
    lsr     r4, r4, #24             @ Y0
    lsr     r10, r10, #24           @ Y1
    orr     r4, r4, r10, lsl #8
    and     r6, r6, #0xff00
    orr     r4, r4, r6, lsl #8
    and     r5, r5, #0xff00         @ Cr << 8
    orr     r4, r4, r5, lsl #16
    str     r4, [r0], #4
    subs    r1, r1, #1
    bne     1b
2:  pop     {r4-r11, pc}
    .size FM_Negative_row, . - FM_Negative_row
