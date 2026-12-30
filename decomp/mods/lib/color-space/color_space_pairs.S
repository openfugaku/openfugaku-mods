/* x70_color_space_pairs(tables, words, end): lib/color-space's row kernel for ARMv7 (ARM state), the bytes of
 * color_space.c's C loop. [words, end) is one row of packed Y0 Y1 Cb Cr words, end > words.
 *
 * The C compiler keeps 14 live values in 11 registers by spilling about 20 words a pair. Here the tables' base, the
 * encode table, the matrix and the pair's three chroma offsets stay in registers for the whole pair, a pixel's work
 * fits r10-r12 and lr, and only the first pixel's Y and R | B << 16 cross the second pixel on the stack.
 *
 * struct x70_color_space_tables offsets (x70_color_space.h; color_space.c asserts them). */
#define LOW 12288           /* low[4096], then high[4096] */
#define MATRIX 20480        /* matrix[4], chroma_round */
#define CHROMA 20480        /* base of the per-code tables: dr +20, db +1044, dg_cb +2068, dg_cr +3092 */

#if defined(__arm__)
    .syntax unified
    .arch armv7-a
    .arm
    .text

/* \x: linear Q16 0..65535 -> its output code. */
.macro ENCODE x
    cmp     \x, #4096
    lsrhs   \x, \x, #4
    addhs   \x, \x, #4096
    ldrb    \x, [r2, \x]
.endm

/* One pixel. In: r10 luma code; r7 dr, r8 db, r9 dg in 1/16 codes. Out: lr = Y in Q16, r11 = R | B << 16 (codes).
 * Uses r10, r12. The three decodes are issued together, then the two products, so no load feeds the next
 * instruction. */
.macro PIXEL
    add     r11, r9, r10, lsl #4
    add     r12, r7, r10, lsl #4
    add     lr, r8, r10, lsl #4
    usat    r11, #12, r11
    usat    r12, #12, r12
    usat    lr, #12, lr
    add     r11, r0, r11, lsl #1
    add     r12, r0, r12, lsl #1
    add     lr, r0, lr, lsl #1
    ldrh    r10, [r11]              @ linear G
    ldrh    r11, [r12]              @ linear R
    ldrh    r12, [lr]               @ linear B
    mul     lr, r4, r10
    mla     r11, r3, r11, lr        @ R from R and G, Q30
    mul     lr, r5, r10
    mla     r12, r6, r12, lr        @ B from G and B
    add     r11, r11, #8192
    add     r12, r12, #8192
    usat    r11, #16, r11, asr #14
    usat    r12, #16, r12, asr #14
    ENCODE  r11
    ENCODE  r12
    ENCODE  r10
    ldr     lr, [sp, #8]            @ 19595 | 7471 << 16
    orr     r11, r11, r12, lsl #16
    movw    r12, #38470
    smuad   lr, r11, lr             @ 19595 R + 7471 B
    mla     lr, r12, r10, lr        @ + 38470 G
.endm

    .global x70_color_space_pairs
    .type x70_color_space_pairs, %function
x70_color_space_pairs:
    push    {r4, r5, r6, r7, r8, r9, r10, r11, lr}
    sub     sp, sp, #20             @ [0] end, [4] chroma_round, [8] Y weights, [12] Y0, [16] R0 | B0 << 16
    str     r2, [sp]
    add     r12, r0, #MATRIX
    ldr     r3, [r12]
    ldr     r4, [r12, #4]
    ldr     r5, [r12, #8]
    ldr     r6, [r12, #12]
    ldr     lr, [r12, #16]
    str     lr, [sp, #4]
    movw    lr, #19595
    movt    lr, #7471
    str     lr, [sp, #8]
    add     r2, r0, #LOW
1:
    ldr     r10, [r1]
    add     r12, r0, #CHROMA
    lsr     lr, r10, #16
    sub     lr, lr, #0x8000
    cmp     lr, #0x80
    beq     4f
    lsr     r11, r10, #24           @ Cr
    ubfx    lr, r10, #16, #8        @ Cb
    add     r11, r12, r11, lsl #2
    add     lr, r12, lr, lsl #2
    ldr     r7, [r11, #20]
    ldr     r9, [r11, #3092]
    ldr     r8, [lr, #1044]
    ldr     lr, [lr, #2068]
    and     r10, r10, #255
    add     r9, r9, lr
    asr     r9, r9, #12
    PIXEL
    ldrb    r10, [r1, #1]
    ldrb    r12, [r1]
    cmp     r10, r12
    beq     3f
    str     lr, [sp, #12]
    str     r11, [sp, #16]
    PIXEL
    ldr     r10, [sp, #12]
    ldr     r12, [sp, #16]
    add     r11, r11, r12
2:  /* r10 Y0, lr Y1, r11 (R0 + R1) | (B0 + B1) << 16. */
    add     r12, r10, lr
    lsr     r7, r11, #16
    uxth    r8, r11
    rsb     r7, r12, r7, lsl #16
    rsb     r8, r12, r8, lsl #16
    add     r7, r7, #128
    add     r8, r8, #128
    movw    r9, #9246
    asr     r7, r7, #8
    movw    r12, #11686
    asr     r8, r8, #8
    mul     r7, r9, r7
    ldr     r9, [sp, #4]
    mul     r8, r12, r8
    add     r10, r10, #32768
    add     lr, lr, #32768
    add     r7, r7, r9
    add     r8, r8, r9
    mov     r12, #128
    add     r7, r12, r7, asr #23
    add     r8, r12, r8, asr #23
    usat    r7, #8, r7
    usat    r8, #8, r8
    lsr     r10, r10, #16
    lsr     lr, lr, #16
    orr     r10, r10, r7, lsl #16
    orr     r10, r10, lr, lsl #8
    orr     r10, r10, r8, lsl #24
    ldr     r12, [sp]
    str     r10, [r1], #4
    cmp     r1, r12
    bne     1b
    add     sp, sp, #20
    pop     {r4, r5, r6, r7, r8, r9, r10, r11, pc}
3:  /* Equal lumas: the second pixel is the first. */
    mov     r10, lr
    add     r11, r11, r11
    b       2b
4:  /* Gray (Cb = Cr = 128): each luma's decode through the encoding; chroma stays 128. */
    and     r11, r10, #255
    ubfx    r12, r10, #8, #8
    add     r11, r0, r11, lsl #5
    add     r12, r0, r12, lsl #5
    ldrh    r11, [r11]
    ldrh    r12, [r12]
    ENCODE  r11
    ENCODE  r12
    orr     r11, r11, r12, lsl #8
    orr     r11, r11, #0x80000000
    orr     r11, r11, #0x00800000
    ldr     r12, [sp]
    str     r11, [r1], #4
    cmp     r1, r12
    bne     1b
    add     sp, sp, #20
    pop     {r4, r5, r6, r7, r8, r9, r10, r11, pc}
    .size x70_color_space_pairs, . - x70_color_space_pairs
#endif
