/* The matte's two inner loops in ARM state with core registers (the Cortex-A7 of the X-Processor 4); ../../kernel.h says
 * what they compute and ../../bilinear.c has the same arithmetic in C. The luma line is read as unaligned words, two
 * neighbouring samples at once: it is ordinary cached memory. */
    .syntax unified
    .arm
    .text

    .macro blend_pair a, b, p, q        @ in: packed words a, b. out: a = Y0 | Y1 << 16, b = Cb | Cr << 16
    uxtb16  \p, \a                      @ Y0, Cb of the top row
    uxtb16  \q, \a, ror #8              @ Y1, Cr
    uxtb16  \a, \b
    uxtb16  \b, \b, ror #8
    sub     \a, \a, \p
    sub     \b, \b, \q
    add     \p, r11, \p, lsl #8         @ 256 value - 32640 in each half
    add     \q, r11, \q, lsl #8
    mla     \p, \a, r10, \p
    mla     \q, \b, r10, \q
    pkhbt   \a, \p, \q, lsl #16
    pkhtb   \b, \q, \p, asr #16
    .endm

@ void matte_blend_rows(const uint32_t *top, const uint32_t *bottom, int16_t *luma, int16_t *chroma, uint32_t f,
@                       uint32_t pairs)
    .global matte_blend_rows
    .type matte_blend_rows, %function
matte_blend_rows:
    push    {r4-r11, lr}
    ldr     r10, [sp, #36]              @ f
    ldr     r12, [sp, #40]              @ pairs
    movw    r11, #0x8080                @ MATTE_LINE_BIAS
    movt    r11, #0x8080
    subs    r12, r12, #8
    blt     2f
1:  pld     [r0, #192]
    pld     [r1, #192]
    .rept 4
    ldrd    r4, r5, [r0], #8
    ldrd    r6, r7, [r1], #8
    blend_pair r4, r6, r8, r9
    blend_pair r5, r7, r8, r9
    strd    r4, r5, [r2], #8
    strd    r6, r7, [r3], #8
    .endr
    subs    r12, r12, #8
    bge     1b
2:  adds    r12, r12, #8
    beq     4f
3:  ldr     r4, [r0], #4
    ldr     r6, [r1], #4
    blend_pair r4, r6, r8, r9
    str     r4, [r2], #4
    str     r6, [r3], #4
    subs    r12, r12, #1
    bne     3b
4:  pop     {r4-r11, pc}
    .size matte_blend_rows, .-matte_blend_rows

    .macro scale_pair
    ldm     r0!, {r4-r9}                @ chroma offset and weights, luma 0 and luma 1 offset and weights
    ldr     r6, [r1, r6]
    ldr     r8, [r1, r8]
    smlad   r6, r6, r7, r10             @ Y0 << 23
    smlad   r7, r8, r9, r10             @ Y1 << 23
    ldrd    r8, r9, [r2, r4]            @ two neighbouring pairs' Cb, Cr
    pkhbt   r4, r8, r9, lsl #16
    pkhtb   r8, r9, r8, asr #16
    smlad   r4, r4, r5, r10
    smlad   r8, r8, r5, r10
    pkhtb   r4, r4, r6, asr #16         @ Y0 and Cb, each << 7 in its half
    pkhtb   r8, r8, r7, asr #16         @ Y1 and Cr
    and     r4, r11, r4, ror #7
    and     r8, r11, r8, ror #7
    orr     r4, r4, r8, lsl #8
    str     r4, [r3], #4
    .endm

@ void matte_scale_row(const struct matte_column *columns, const int16_t *luma, const int16_t *chroma, uint32_t *out,
@                      uint32_t pairs)
    .global matte_scale_row
    .type matte_scale_row, %function
matte_scale_row:
    push    {r4-r11, lr}
    ldr     r12, [sp, #36]              @ pairs
    movw    r10, #0x8080                @ MATTE_ROUND
    movt    r10, #0x3fff
    movw    r11, #0xff                  @ the even bytes
    movt    r11, #0xff
    subs    r12, r12, #4
    blt     2f
1:  .rept 4
    scale_pair
    .endr
    subs    r12, r12, #4
    bge     1b
2:  adds    r12, r12, #4
    beq     4f
3:  scale_pair
    subs    r12, r12, #1
    bne     3b
4:  pop     {r4-r11, pc}
    .size matte_scale_row, .-matte_scale_row
