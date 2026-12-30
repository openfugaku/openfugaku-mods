/* The tone pass's pixel loop (ARMv7, ARM state), byte for byte tone_fx.c's pair():
 *
 *   void x70_tone_run(const struct x70_tone_tables *t, unsigned int *words, unsigned int count,
 *                     unsigned int gain)
 *
 * `count` Y0 Y1 Cb Cr words in place at one vignette gain (Q15; X70_TONE_UNITY: none). Per pair: the two
 * lumas through luma[]; the sums[] entry of their sum (x70_tone_fx.h): Cb x scale + cb (Cr's alike) is
 * (C - 128) scale + 128 + 256 (offset + 128), so >> 8 is the output code; with a gain g, Y = (Y g + 16384)
 * >> 15 and the chroma ((code - 128) g + 16384) >> 15 + 128, saturated. Two pairs per loop. The C in
 * tone_fx.c is the model (tests/test_tone_arm.py compares the two on the emulated CPU).
 */
    .syntax unified
    .arm
    .text
    .global x70_tone_run
    .type   x70_tone_run, %function
    .align  2
    .equ    SUMS, 256 + 1024 + 2048     @ offsetof(struct x70_tone_tables, sums), 16-byte entries

    /* r0 luma[], r1 the pair, r3 sums[]; r4-r11 scratch. */
    .macro  plain
    ldr     r4, [r1]
    uxtb    r5, r4
    ubfx    r6, r4, #8, #8
    ldrb    r5, [r0, r5]                @ y0
    ldrb    r6, [r0, r6]                @ y1
    uxtb16  r7, r4, ror #16             @ Cb in the low half
    uxtb16  r8, r4, ror #8              @ Cr in the high half
    add     r9, r5, r6
    add     r9, r3, r9, lsl #4
    ldm     r9, {r9, r10, r11}          @ scale, cb, cr
    smlabb  r10, r7, r9, r10
    smlatb  r11, r8, r9, r11
    usat    r10, #8, r10, asr #8
    usat    r11, #8, r11, asr #8
    orr     r5, r5, r6, lsl #8
    orr     r5, r5, r10, lsl #16
    orr     r5, r5, r11, lsl #24
    str     r5, [r1], #4
    .endm

    /* r0 luma[], r1 the pair, r3 sums[], r4 g, r5 16384, r6 the chroma constant; r7-r12, lr scratch. */
    .macro  gained
    ldr     r7, [r1]
    uxtb    r8, r7
    ubfx    r9, r7, #8, #8
    ldrb    r8, [r0, r8]
    ldrb    r9, [r0, r9]
    uxtb16  r10, r7, ror #16
    uxtb16  r7, r7, ror #8
    add     r11, r8, r9
    add     r11, r3, r11, lsl #4
    ldm     r11, {r11, r12, lr}
    smlabb  r12, r10, r11, r12
    smlatb  lr, r7, r11, lr
    asr     r12, r12, #8                @ Cb code before the gain (may lie outside 0..255)
    asr     lr, lr, #8
    mla     r12, r12, r4, r6
    mla     lr, lr, r4, r6
    usat    r12, #8, r12, asr #15
    usat    lr, #8, lr, asr #15
    mla     r8, r8, r4, r5
    mla     r9, r9, r4, r5
    lsr     r8, r8, #15
    lsr     r9, r9, #15
    orr     r8, r8, r9, lsl #8
    orr     r8, r8, r12, lsl #16
    orr     r8, r8, lr, lsl #24
    str     r8, [r1], #4
    .endm

x70_tone_run:
    cmp     r2, #0
    bxeq    lr
    push    {r4-r11, lr}
    add     r2, r1, r2, lsl #2          @ end
    cmp     r3, #32768
    bne     .Lgain
    add     r3, r0, #SUMS
    sub     r12, r2, r1
    tst     r12, #4                     @ an odd count: one pair first
    beq     .Lplain
    plain
    cmp     r1, r2
    beq     .Ldone
.Lplain:
    plain
    plain
    cmp     r1, r2
    bne     .Lplain
.Ldone:
    pop     {r4-r11, pc}

    /* r6 = 16384 + 128 * 2^15 - 128 g: (code g + r6) >> 15 = ((code - 128) g + 16384) >> 15 + 128. */
.Lgain:
    mov     r4, r3                      @ g
    add     r3, r0, #SUMS
    mov     r5, #16384
    movw    r6, #0x4000
    movt    r6, #0x40
    sub     r6, r6, r4, lsl #7
    sub     r7, r2, r1
    tst     r7, #4
    beq     .Lgain_loop
    gained
    cmp     r1, r2
    beq     .Ldone
.Lgain_loop:
    gained
    gained
    cmp     r1, r2
    bne     .Lgain_loop
    pop     {r4-r11, pc}
    .size   x70_tone_run, .-x70_tone_run
