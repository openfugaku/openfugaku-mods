/* MIST FILTER's compositing loop (ARMv7, ARM state), byte for byte mist.c's C model of it:
 *
 *   void x70_mist_pairs(u32 *row, const struct tile *tile, u32 count, const unsigned char *look,
 *                       const struct pairs_row *pr)
 *
 * Tiles in order (struct tile, 11 words), each its n pairs from where the last ended. Per tile, at the row
 * weight wy: the first pair's light code h = ((h0 + hd wy) << 8) + (g0 + gd wy) w0 and its step
 * (g0 + gd wy) step >> 8, the light color kb = (kb0 + kbd wy) >> 9 and kr alike. Per pair the light code
 * (h + *dp) >> 16 (dp steps two words, h by its step); the output lumas look[0][Y][code]; at the mean luma
 * m the chroma scale cs = look[1][m][code] and the light's luma ad = look[2][m][code]; each chroma
 * C cs + (128 - cs) 128 + ad k, plus the WARM tint of the output lumas' sum (tint[o0 + o1]: Cb low, Cr
 * high, signed) when there is one; >> 7, saturated. tests/test_mist_arm.py compares it with the C.
 */
    .syntax unified
    .arm
    .text
    .global x70_mist_pairs
    .type   x70_mist_pairs, %function
    .align  2
    @ Frame after the push: [sp] wy, [sp, #4] step, [sp, #8] dither row, [sp, #12] tint, [sp, #16] next tile,
    @ [sp, #20] tiles' end, [sp, #24] the tile's end (WARM).
    .equ    WY, 0
    .equ    STEP, 4
    .equ    DROW, 8
    .equ    TINT, 12
    .equ    NEXT, 16
    .equ    LAST, 20
    .equ    END, 24
x70_mist_pairs:
    cmp     r2, #0
    bxeq    lr
    push    {r4-r11, lr}
    sub     sp, sp, #32
    ldr     r12, [sp, #68]              @ pr (the fifth argument)
    ldm     r12, {r6, r8, r9, r10}      @ wy, step, drow, tint
    stm     sp, {r6, r8, r9, r10}
    mov     r12, #44
    mla     r12, r2, r12, r1
    str     r12, [sp, #LAST]
    str     r1, [sp, #NEXT]
    mov     r5, r3                      @ look
    mov     r7, #16384

    /* The tile: h (r2), its step (r3), dp (r4), kbkr (r8), the end (r1). */
    .macro  tile
    ldr     r12, [sp, #NEXT]
    ldr     r6, [sp, #WY]
    ldm     r12!, {r1, r2, r3, r4}      @ h0, hd, g0, gd
    mla     r1, r2, r6, r1              @ h0 + hd wy
    mla     r3, r4, r6, r3              @ g0 + gd wy
    ldm     r12!, {r2, r4, r8, r9}      @ kb0, kbd, kr0, krd
    mla     r2, r4, r6, r2
    mla     r8, r9, r6, r8
    asr     r2, r2, #9
    asr     r8, r8, #9
    pkhbt   r8, r2, r8, lsl #16         @ kb low, kr high
    ldm     r12!, {r2, r4, r9}          @ w0, n, doff
    str     r12, [sp, #NEXT]
    mul     r2, r3, r2
    add     r2, r2, r1, lsl #8          @ h
    ldr     r6, [sp, #STEP]
    mul     r3, r6, r3
    asr     r3, r3, #8                  @ h's step per pair
    add     r1, r0, r4, lsl #2          @ end
    ldr     r6, [sp, #DROW]
    add     r4, r6, r9                  @ dp
    .endm

    ldr     r10, [sp, #TINT]
    cmp     r10, #0
    bne     .Ltinted
.Ltile:
    tile
    cmp     r0, r1                      @ a tile with no pairs (reduction 2's first) is skipped, as in the C model
    beq     .Lnext_tile
.Lpair:
    ldr     r9, [r0]
    ldr     r10, [r4], #8
    add     r10, r2, r10
    add     r10, r5, r10, lsr #16       @ look[0] + code
    add     r2, r2, r3
    uxtb    r11, r9                     @ Y0
    ubfx    r12, r9, #8, #8             @ Y1
    add     lr, r11, r12
    ldrb    r11, [r10, r11, lsl #8]     @ o0
    ldrb    r12, [r10, r12, lsl #8]     @ o1
    orr     r11, r11, r12, lsl #8
    lsr     lr, lr, #1                  @ m
    add     r10, r10, #65536
    ldrb    r12, [r10, lr, lsl #8]      @ cs
    add     r10, r10, #65536
    ldrb    r10, [r10, lr, lsl #8]      @ ad
    uxtb16  lr, r9, ror #16             @ Cb low, Y0 high
    uxtb16  r9, r9, ror #8              @ Y1 low, Cr high
    sub     r6, r7, r12, lsl #7         @ (128 - cs) 128
    smlabb  lr, lr, r12, r6             @ Cb cs + that
    smlatb  r9, r9, r12, r6
    smlabb  lr, r10, r8, lr             @ + ad kb
    smlabt  r9, r10, r8, r9             @ + ad kr
    usat    lr, #8, lr, asr #7
    usat    r9, #8, r9, asr #7
    orr     r11, r11, lr, lsl #16
    orr     r11, r11, r9, lsl #24
    str     r11, [r0], #4
    cmp     r0, r1
    bne     .Lpair
.Lnext_tile:
    ldr     r1, [sp, #NEXT]
    ldr     r9, [sp, #LAST]
    cmp     r1, r9
    bne     .Ltile
    add     sp, sp, #32
    pop     {r4-r11, pc}

.Ltinted:                               @ r6: kbkr, r8: the tint table; the end on the stack
    tile
    mov     r6, r8
    ldr     r8, [sp, #TINT]
    str     r1, [sp, #END]
    cmp     r0, r1
    beq     .Ltinted_next
.Ltpair:
    ldr     r9, [r0]
    ldr     r10, [r4], #8
    add     r10, r2, r10
    add     r10, r5, r10, lsr #16
    add     r2, r2, r3
    uxtb    r11, r9
    ubfx    r12, r9, #8, #8
    add     lr, r11, r12
    lsr     lr, lr, #1
    ldrb    r11, [r10, r11, lsl #8]
    ldrb    r12, [r10, r12, lsl #8]
    add     r1, r11, r12
    orr     r11, r11, r12, lsl #8
    ldr     r1, [r8, r1, lsl #2]        @ tint[o0 + o1]
    add     r10, r10, #65536
    ldrb    r12, [r10, lr, lsl #8]
    add     r10, r10, #65536
    ldrb    r10, [r10, lr, lsl #8]
    uxtb16  lr, r9, ror #16
    uxtb16  r9, r9, ror #8
    smlabb  lr, lr, r12, r7
    smlatb  r9, r9, r12, r7
    sub     lr, lr, r12, lsl #7
    sub     r9, r9, r12, lsl #7
    sxtah   lr, lr, r1
    sxtah   r9, r9, r1, ror #16
    smlabb  lr, r10, r6, lr
    smlabt  r9, r10, r6, r9
    usat    lr, #8, lr, asr #7
    usat    r9, #8, r9, asr #7
    orr     r11, r11, lr, lsl #16
    orr     r11, r11, r9, lsl #24
    str     r11, [r0], #4
    ldr     r1, [sp, #END]
    cmp     r0, r1
    bne     .Ltpair
.Ltinted_next:
    ldr     r1, [sp, #NEXT]
    ldr     r9, [sp, #LAST]
    cmp     r1, r9
    bne     .Ltinted
    add     sp, sp, #32
    pop     {r4-r11, pc}
    .size   x70_mist_pairs, .-x70_mist_pairs
