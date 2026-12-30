@ lib/smooth-skin: the per-pixel loops (smooth_skin.c has the same loops in C, which the tests compare).
@ ARMv6 media instructions: UADD16 / UXTAB16 / SSUB16 on halfword pairs, PKHBT, SMUAD, USAT; PLD ahead of every
@ raster row and ring stream.
    .syntax unified
    .arm
    .text

@ void x70_smooth_skin_quarter(unsigned short *q, unsigned short *spread, const unsigned char *r0,
@                              const unsigned char *r1, const unsigned char *r2, const unsigned char *r3,
@                              unsigned int cells)
@ Per block of two pairs of four raster rows: H of rows r0 + r1 and r2 + r3 as halfword pairs (PKHBT, UXTAB16),
@ Q their sum, and (sum of (4 H - Q)^2 + 512) >> 10 (SSUB16, SMUAD, SMLAD; |4 H - Q| < 2^12).
    .macro QUARTER_H out, a, b
    ldm     \a!, {r7, r8}
    ldm     \b!, {r9, r10}
    pkhbt   r7, r7, r8, lsl #16
    pkhbt   r9, r9, r10, lsl #16
    uxtb16  \out, r7
    uxtab16 \out, \out, r7, ror #8
    uxtab16 \out, \out, r9
    uxtab16 \out, \out, r9, ror #8
    .endm
    .global x70_smooth_skin_quarter
    .type x70_smooth_skin_quarter, %function
x70_smooth_skin_quarter:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    ldr     r6, [sp, #44]
    cmp     r6, #0
    popeq   {r4-r11, pc}
1:  pld     [r2, #64]
    pld     [r3, #64]
    pld     [r4, #64]
    pld     [r5, #64]
    QUARTER_H r11, r2, r3           @ H of the first half row, two columns
    QUARTER_H r12, r4, r5
    uadd16  r7, r11, r12
    add     r7, r7, r7, lsl #16
    lsr     r7, r7, #16             @ Q
    strh    r7, [r0], #2
    orr     r7, r7, r7, lsl #16
    lsl     r11, r11, #2
    lsl     r12, r12, #2
    ssub16  r11, r11, r7
    ssub16  r12, r12, r7
    smuad   r11, r11, r11
    smlad   r11, r12, r12, r11
    add     r11, r11, #512
    lsr     r11, r11, #10
    strh    r11, [r1], #2
    subs    r6, r6, #1
    bne     1b
    pop     {r4-r11, pc}
    .size x70_smooth_skin_quarter, . - x70_smooth_skin_quarter

@ void x70_smooth_skin_columns(unsigned short *v3, unsigned short *v5, const unsigned short *q0, const unsigned short *q1,
@                              const unsigned short *q2, const unsigned short *q3, const unsigned short *q4,
@                              unsigned int count)
@ v3 = q1 + q2 + q3, v5 = v3 + q0 + q4 per block, two blocks a step on halfword pairs (all word-aligned). No sum
@ reaches 2^16.
    .macro COLUMNS2
    ldr     r10, [r3], #4
    ldr     r11, [r6], #4
    ldr     r12, [r7], #4
    uadd16  r10, r10, r11
    uadd16  r10, r10, r12
    str     r10, [r0], #4
    ldr     r11, [r2], #4
    ldr     r12, [r8], #4
    uadd16  r10, r10, r11
    uadd16  r10, r10, r12
    str     r10, [r1], #4
    .endm
    .global x70_smooth_skin_columns
    .type x70_smooth_skin_columns, %function
x70_smooth_skin_columns:
    push    {r4-r11, lr}
    ldr     r6, [sp, #36]
    ldr     r7, [sp, #40]
    ldr     r8, [sp, #44]
    ldr     r9, [sp, #48]
    subs    r9, r9, #4
    blo     2f
1:  pld     [r2, #64]
    pld     [r3, #64]
    pld     [r6, #64]
    pld     [r7, #64]
    pld     [r8, #64]
    COLUMNS2
    COLUMNS2
    subs    r9, r9, #4
    bhs     1b
2:  adds    r9, r9, #4
    popeq   {r4-r11, pc}
    cmp     r9, #2
    blo     3f
    COLUMNS2
    subs    r9, r9, #2
    popeq   {r4-r11, pc}
3:  ldrh    r10, [r3]
    ldrh    r11, [r6]
    ldrh    r12, [r7]
    add     r10, r10, r11
    add     r10, r10, r12
    strh    r10, [r0]
    ldrh    r11, [r2]
    ldrh    r12, [r8]
    add     r10, r10, r11
    add     r10, r10, r12
    strh    r10, [r1]
    pop     {r4-r11, pc}
    .size x70_smooth_skin_columns, . - x70_smooth_skin_columns

@ void x70_smooth_skin_bandq(unsigned int *b48, unsigned int *square, const unsigned short *q,
@                            const unsigned short *spread, const unsigned short *v3, const unsigned short *v5,
@                            unsigned int w3, unsigned int w5, unsigned int count)
@ Per block: B4 = (w3 7282 + 2^15) >> 16, B8 = (w5 2621 + 2^15) >> 16, B4 | B8 << 16, and
@ (((Q - B8)^2 + 128) >> 8) + spread; before each later block j, w3 += v3[j + 3] - v3[j], w5 += v5[j + 4] - v5[j - 1].
    .global x70_smooth_skin_bandq
    .type x70_smooth_skin_bandq, %function
x70_smooth_skin_bandq:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    ldr     r6, [sp, #44]
    ldr     r7, [sp, #48]
    ldr     r8, [sp, #52]
    sub     r5, r5, #2              @ v5[j - 1], read before each later block
    movw    r9, #7282
    movw    r10, #2621
    mov     r11, #32768
    b       2f
@ Each window's two loads come before the write-back one, so neither waits on its base; the multiplies issue back to
@ back and the spread loads in the square's shadow.
1:  ldrh    r12, [r4, #8]
    ldrh    lr, [r4, #2]!
    add     r6, r6, r12
    ldrh    r12, [r5, #12]
    sub     r6, r6, lr
    ldrh    lr, [r5, #2]!
    add     r7, r7, r12
    sub     r7, r7, lr
2:  mla     r12, r6, r9, r11
    mla     lr, r7, r10, r11
    lsr     r12, r12, #16           @ B4
    lsr     lr, lr, #16             @ B8
    orr     r12, r12, lr, lsl #16
    str     r12, [r0], #4
    ldrh    r12, [r2], #2
    sub     r12, r12, lr            @ Q - B8
    mul     lr, r12, r12
    ldrh    r12, [r3], #2
    add     lr, lr, #128
    add     lr, r12, lr, lsr #8
    str     lr, [r1], #4
    subs    r8, r8, #1
    bne     1b
    pop     {r4-r11, pc}
    .size x70_smooth_skin_bandq, . - x70_smooth_skin_bandq

@ void x70_smooth_skin_column3(unsigned int *w, const unsigned int *a, const unsigned int *b, const unsigned int *c,
@                              unsigned int count)
@ w = a + b + c per block.
    .macro COLUMN3
    ldr     r5, [r1], #4
    ldr     r6, [r2], #4
    ldr     r7, [r3], #4
    add     r5, r5, r6
    add     r5, r5, r7
    str     r5, [r0], #4
    .endm
    .global x70_smooth_skin_column3
    .type x70_smooth_skin_column3, %function
x70_smooth_skin_column3:
    push    {r4-r7, lr}
    ldr     r4, [sp, #20]
    subs    r4, r4, #2
    blo     2f
1:  pld     [r1, #64]
    pld     [r2, #64]
    pld     [r3, #64]
    COLUMN3
    COLUMN3
    subs    r4, r4, #2
    bhs     1b
2:  adds    r4, r4, #2
    popeq   {r4-r7, pc}
    COLUMN3
    pop     {r4-r7, pc}
    .size x70_smooth_skin_column3, . - x70_smooth_skin_column3

@ void x70_smooth_skin_gateq(int *d, unsigned char *fine, const unsigned int *b48, const unsigned short *q,
@                            const unsigned int *w, unsigned int sum, const unsigned char (*cut)[4], unsigned int count)
@ Per block: V = usat16((sum 455 + 2^11) >> 12), its gate index (V below 16, else 120 - 4 clz(V) + (V >> (29 -
@ clz V))), the index's 128 - k (cut0 | cut1 << 8 | cut2 << 16), D = cut0 (B8 - B4) - cut1 (Q - B4) and
@ 128 - k2; before each later block j, sum += w[j + 2] - w[j - 1].
    .global x70_smooth_skin_gateq
    .type x70_smooth_skin_gateq, %function
x70_smooth_skin_gateq:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    ldr     r6, [sp, #44]
    ldr     r7, [sp, #48]
    sub     r4, r4, #4              @ w[j - 1], read before each later block
    movw    r8, #455
    mov     r9, #2048
    b       2f
@ V's rounding shift folds into USAT (S 455 + 2^11 stays below 2^31); B4 | B8 loads in the multiply's shadow and Q in
@ the table load's.
1:  ldr     r10, [r4, #16]
    ldr     lr, [r4, #4]!
    add     r5, r5, r10
    sub     r5, r5, lr
2:  mla     r10, r5, r8, r9
    ldr     lr, [r2], #4            @ B4 | B8 << 16
    usat    r10, #16, r10, asr #12  @ V
    clz     r12, r10
    rsb     r11, r12, #29
    lsr     r11, r10, r11
    sub     r11, r11, r12, lsl #2
    cmp     r10, #16
    add     r11, r11, #120
    movlo   r11, r10                @ gate index
    ldr     r12, [r6, r11, lsl #2]
    uxth    r11, lr                 @ B4
    ldrh    r10, [r3], #2
    rsb     lr, r11, lr, lsr #16    @ B8 - B4
    sub     r10, r10, r11           @ Q - B4
    uxtb    r11, r12
    mul     lr, r11, lr
    ubfx    r11, r12, #8, #8
    lsr     r12, r12, #16
    mls     lr, r11, r10, lr
    strb    r12, [r1], #1
    str     lr, [r0], #4
    subs    r7, r7, #1
    bne     1b
    pop     {r4-r11, pc}
    .size x70_smooth_skin_gateq, . - x70_smooth_skin_gateq

@ void x70_smooth_skin_blend(int *vd, int *vq, const int *da, const int *db, const unsigned short *qa,
@                            const unsigned short *qb, unsigned int weights, unsigned int count)
@ vd = wa da + wb db + 2^13, vq = wa qa + wb qb per block (wa | wb << 16 in weights), four blocks a step.
    .macro BLEND
    ldr     r10, [r2], #4
    ldr     r11, [r3], #4
    ldrh    r12, [r4], #2
    ldrh    lr, [r5], #2
    mla     r10, r10, r6, r9
    mul     r12, r12, r6
    mla     r10, r11, r7, r10
    mla     r12, lr, r7, r12
    str     r10, [r0], #4
    str     r12, [r1], #4
    .endm
    .global x70_smooth_skin_blend
    .type x70_smooth_skin_blend, %function
x70_smooth_skin_blend:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    ldr     r7, [sp, #44]
    ldr     r8, [sp, #48]
    uxth    r6, r7
    lsr     r7, r7, #16
    mov     r9, #8192
    subs    r8, r8, #4
    blo     2f
1:  pld     [r2, #64]
    pld     [r3, #64]
    pld     [r4, #64]
    pld     [r5, #64]
    BLEND
    BLEND
    BLEND
    BLEND
    subs    r8, r8, #4
    bhs     1b
2:  adds    r8, r8, #4
    popeq   {r4-r11, pc}
3:  BLEND
    subs    r8, r8, #1
    bne     3b
    pop     {r4-r11, pc}
    .size x70_smooth_skin_blend, . - x70_smooth_skin_blend

@ void x70_smooth_skin_out(unsigned char *row, const int *vd, const int *vq, const unsigned char *fine,
@                          unsigned int cells)
@ Per block of 4 pixels: g = vd + c vq of the block left of it, it and the one right of it (c = 128 - k2 of the
@ block), p = 3 g0 + 5 g1, g0 + 7 g1, 7 g1 + g2, 5 g1 + 3 g2 (as 8 g1 - 3 e, 8 g1 - e, 8 g1 + f, 8 g1 + 3 f with
@ e = g1 - g0, f = g2 - g1), Y' = usat8(Y + ((p - 1024 c Y) >> 17)) = usat8((p + Y 1024 (128 - c)) >> 17) (Y 2^17 is
@ a multiple of 2^17, so the floor is the same), in place (pixels 0, 1, 4, 5 of the block's two pairs), the four
@ pixels interleaved. |p| stays below 2^27.
    .global x70_smooth_skin_out
    .type x70_smooth_skin_out, %function
x70_smooth_skin_out:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    cmp     r4, #0
    popeq   {r4-r11, pc}
1:  pld     [r0, #64]
    ldrb    r11, [r3], #1
    ldm     r1, {r5, r6, r7}
    ldm     r2, {r8, r9, r10}
    add     r1, r1, #4
    add     r2, r2, #4
    mla     r5, r8, r11, r5         @ g0
    mla     r6, r9, r11, r6         @ g1
    mla     r7, r10, r11, r7        @ g2
    rsb     r8, r11, #128
    lsl     r8, r8, #10             @ 1024 (128 - c)
    sub     r9, r6, r5              @ e
    ldrb    r5, [r0]
    sub     r10, r7, r6             @ f
    ldrb    r11, [r0, #1]
    add     r12, r9, r9, lsl #1
    ldrb    lr, [r0, #4]
    rsb     r12, r12, r6, lsl #3    @ p0
    rsb     r9, r9, r6, lsl #3      @ p1
    add     r7, r10, r6, lsl #3     @ p2
    ldrb    r6, [r0, #5]
    add     r10, r7, r10, lsl #1    @ p3
    mla     r12, r5, r8, r12
    mla     r9, r11, r8, r9
    mla     r7, lr, r8, r7
    mla     r10, r6, r8, r10
    usat    r12, #8, r12, asr #17
    usat    r9, #8, r9, asr #17
    usat    r7, #8, r7, asr #17
    usat    r10, #8, r10, asr #17
    strb    r12, [r0]
    strb    r9, [r0, #1]
    strb    r7, [r0, #4]
    strb    r10, [r0, #5]
    add     r0, r0, #8
    subs    r4, r4, #1
    bne     1b
    pop     {r4-r11, pc}
    .size x70_smooth_skin_out, . - x70_smooth_skin_out
