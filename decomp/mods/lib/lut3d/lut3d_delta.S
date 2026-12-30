/* lut3d_rgb_delta(lut, words, end, round): lut3d.h. Delta nodes over the RGB cube hold the table's change
 * with fraction bits (LUT3D_RGB_NODE); the tetrahedral blend of a lookup gives the biased change word D in the
 * plane word's own byte order: (dY + 128, dY + 128, dCb + 128, dCr + 128). UQSUB8 against 0x80808080 splits it
 * into positive and negative parts, applied to any plane word with UQADD8 + UQSUB8. `round` starts the MLA chains.
 *
 * One lookup per 8 words (16 pixels) at their byte mean (UHADD8 tree). When
 * the USAD8 sum of words 0, 2, 5 and 7 from that mean exceeds lut->sad8, or the
 * chroma of words 0 and 7 differs by more than lut->sad8 / 8, each half takes
 * one lookup per 4 words instead, and a half whose 4 words' sum exceeds
 * lut->sad4, or whose ends differ by more than lut->sad4 / 8, one per word. A
 * few words of another hue at a like luma keep the sum small, and their shared
 * change drew 16-pixel steps along the edge (README). end - words is a multiple
 * of 32 bytes. */
.syntax unified
.arm

#include "lut3d_rgb_lookup.inc"

.section .text.lut3d_rgb_delta,"ax"
.global lut3d_rgb_delta
.type lut3d_rgb_delta,%function
lut3d_rgb_delta:
    RGB_DELTA_WALK ends=1
.ltorg
.size lut3d_rgb_delta, .-lut3d_rgb_delta

.section .text.lut3d_rgb_exact,"ax"
.global lut3d_rgb_exact
.type lut3d_rgb_exact,%function
lut3d_rgb_exact:
    uxtb r12, r3
    sub r3, r3, r12, lsr #1
    BIAS_WORD
    ENTER 3072
    ldr r4, [r1]
1:
    str r4, [sp]                 @ remember the exact input and output on a uniform run
    LOOKUP_RGB r4, 1
    ldr r6, [sp]
    ldr r2, [sp, #8]
    uqadd8 r6, r6, r4
    uqsub8 r6, r6, r5
    str r6, [r1], #4
2:
    cmp r1, r2
    beq 9f
    ldr r4, [r1]
    ldr r7, [sp]
    cmp r4, r7
    bne 1b
    str r6, [r1], #4
    b 2b
    LEAVE
.ltorg
.size lut3d_rgb_exact, .-lut3d_rgb_exact

.section .text.FM_Lut3dSampleWord,"ax"
.global FM_Lut3dSampleWord
.type FM_Lut3dSampleWord,%function
FM_Lut3dSampleWord:
    movw r3, #64                @ nearest: half rounding for luma
    movt r3, #128               @ full rounding for Cb and Cr
    BIAS_WORD
    push {r0-r12, lr}
    ldr r3, [r0, #3072]         @ lut->nodes
    mov r4, r1
    LOOKUP_RGB r4, 1
    ssub8 r0, r4, r5            @ signed deltas, before input saturation
    str r0, [sp]
    pop {r0-r12, pc}
.ltorg
.size FM_Lut3dSampleWord, .-FM_Lut3dSampleWord

.section .text.lut3d_rgb_fraction,"ax"
.global lut3d_rgb_fraction
.type lut3d_rgb_fraction,%function
lut3d_rgb_fraction:
    push {r3-r12, lr}
    ldr r3, [r0, #3072]
    mov r4, r1
    LOOKUP_RGB r4, 1, 1         @ Y (Q7) and Cb (Q8) in r4; Cr (Q8) in r11
    ubfx r0, r4, #7, #8         @ lower biased codes in r0
    lsr r5, r4, #24
    lsr r6, r11, #8
    orr r0, r0, r0, lsl #8
    orr r0, r0, r5, lsl #16
    orr r0, r0, r6, lsl #24
    and r1, r4, #127            @ Q8 fractional codes in r1
    lsl r1, r1, #1
    ubfx r5, r4, #16, #8
    uxtb r6, r11
    orr r1, r1, r1, lsl #8
    orr r1, r1, r5, lsl #16
    orr r1, r1, r6, lsl #24
    pop {r3-r12, pc}
.ltorg
.size lut3d_rgb_fraction, .-lut3d_rgb_fraction
