@ The lookup of a table over the RGB cube: the word's full-range BT.601 R, G and B in Q8 (359, 454, 183 and 88 of
@ 256, rounded), each saturated to a byte, index the three axes.
@ The word is the UHADD8 mean of `words` words, and each halving drops half a code a quarter of the time: a mean
@ of 8 is 0.75 code low in every byte, of 4 0.5, and the mean luma's own halving 0.25 more. The three rounding
@ constants add that back to the color the lookup reads (128 + 256 dY + 359 dC for R, 454 for B; 128 - 256 dY +
@ 271 dC for G), so a table that changes with its input is read where the span's colors are.
@ The blend (lut3d_rgb_init's entries: word strides at bit 13, a 13-bit word offset): one node word holds the change
@ of Cb in bits 0-10 and of Cr in bits 21-31, each (d + 128) * 8, and of luma in bits 11-20, (d + 128) * 4. Weights
@ are in 1/32 of a cell, so the luma and Cb sums share one register as 16-bit lanes (luma * 128, Cb * 256) and Cr
@ takes another. [sp, #12] holds the rounding of those two lanes (luma's halved: lut3d_rgb_delta's entry). The three
@ entries are sorted descending by fraction (the cell's tetrahedron). in: r4 or r12. out: r4 = positive part, r5 =
@ negative part; clobbers r2, r5-r12 and lr. Ordered for the Cortex-R4 (README, "Schedule of the RGB
@ lookup"): each load is followed by an instruction that does not read it, so the two issue together.
.set LUT3D_RGB_RB, 359 | 454 << 16
.set LUT3D_RGB_G, 183 | 88 << 16
.macro LOOKUP_RGB in=r4, words=8, fractional=0
.if \words == 8
    .set LUT3D_ROUND_R, 653
    .set LUT3D_ROUND_B, 724
    .set LUT3D_ROUND_G, 75
.elseif \words == 4
    .set LUT3D_ROUND_R, 500
    .set LUT3D_ROUND_B, 547
    .set LUT3D_ROUND_G, 72
.else
    .set LUT3D_ROUND_R, 192
    .set LUT3D_ROUND_B, 192
    .set LUT3D_ROUND_G, 64
.endif
    uxtb r5, \in
    ubfx r8, \in, #16, #8
    lsr r9, \in, #24
    uxtab r5, r5, \in, ror #8
    ldr r10, =LUT3D_RGB_RB      @ the R and B coefficients, 359 and 454, as halfwords
    sub r9, r9, #128            @ Cr about neutral
    ldr r11, =LUT3D_RGB_G       @ G's, 183 and 88
    sub r8, r8, #128            @ Cb about neutral
    movw r6, #LUT3D_ROUND_R     @ rounds each product's shift
    smlabb r6, r9, r10, r6      @ 16-bit products: one issue cycle each, where MLA takes two
    movw r2, #LUT3D_ROUND_G
    smlabb r2, r9, r11, r2
    movw r7, #LUT3D_ROUND_B
    smlabt r2, r8, r11, r2
    lsr r5, r5, #1              @ mean luma
    smlabt r7, r8, r10, r7
    sub r10, r5, r2, asr #8     @ G
    add r11, r0, #1024
    add r6, r5, r6, asr #8      @ R
    usat r8, #8, r10
    add r7, r5, r7, asr #8      @ B
    usat r6, #8, r6
    add lr, r0, #2048
    usat r9, #8, r7
    ldr r8, [r11, r8, lsl #2]   @ G entry
    ldr r7, [r0, r6, lsl #2]    @ R entry
    ldr r9, [lr, r9, lsl #2]    @ B entry
    cmp r7, r8                  @ the sort first: the offset sum does not depend on the order
    movlo r5, r7
    movlo r7, r8
    movlo r8, r5
    add r10, r7, r9
.if \fractional
    mov r2, #0
.else
    ldr r2, [sp, #12]           @ round
.endif
    add r10, r10, r8
    cmp r8, r9
    movlo r5, r8
    ubfx r10, r10, #0, #13
    movlo r8, r9
    movlo r9, r5
    add r10, r3, r10, lsl #2    @ &v0
    cmp r7, r8
    movlo r5, r7
    ldr r11, [r10]              @ v0
    movlo r7, r8
    movlo r8, r5
    ubfx r12, r7, #13, #10
    ubfx r6, r8, #13, #10
    ubfx lr, r9, #13, #10
    lsr r7, r7, #26             @ fractions in 1/32
    lsr r8, r8, #26
    ldr r12, [r10, r12, lsl #2]! @ v1
    lsr r9, r9, #26             @ w3
    ubfx r4, r11, #11, #10      @ luma (v0's unpack fills the writeback waits)
    ldr r6, [r10, r6, lsl #2]!  @ v2
    rsb r5, r7, #32             @ w0
    bfi r4, r11, #16, #11       @ Cb above it
    ldr lr, [r10, lr, lsl #2]   @ v3
    sub r7, r7, r8              @ w1
    lsr r11, r11, #21           @ Cr
    mla r4, r4, r5, r2          @ luma and Cb sums
    lsr r2, r2, #16
    smlabb r11, r11, r5, r2     @ Cr sum
.if !\fractional
    ldr r2, [sp, #48]           @ 128 in every byte
.endif
    sub r8, r8, r9              @ w2
    ubfx r5, r12, #11, #10
    bfi r5, r12, #16, #11
    lsr r12, r12, #21
    mla r4, r5, r7, r4
    smlabb r11, r12, r7, r11
    ubfx r5, r6, #11, #10
    bfi r5, r6, #16, #11
    lsr r6, r6, #21
    mla r4, r5, r8, r4
    smlabb r11, r6, r8, r11
    ubfx r5, lr, #11, #10
    bfi r5, lr, #16, #11
    lsr lr, lr, #21
    mla r4, r5, r9, r4
    smlabb r11, lr, r9, r11
.if !\fractional
    bic r11, r11, #255          @ dCr + 128 in bits 8-15 (a carry into bit 16 shifts out below)
    ubfx r5, r4, #7, #8         @ dY + 128
    orr r11, r11, r4, lsr #24   @ dCb + 128 below it
    orr r5, r5, r5, lsl #8
    orr r11, r5, r11, lsl #16   @ D, biased change
    uqsub8 r4, r11, r2          @ positive part
    uqsub8 r5, r2, r11          @ negative part
.endif
.endm

@ r12 = 128 in every byte, the bias of a change word: ENTER keeps it at [sp, #48] for the lookups.
.macro BIAS_WORD
    mov r12, #128
    orr r12, r12, r12, lsl #8
    orr r12, r12, r12, lsl #16
.endm

#include "lut3d_span.inc"

@ ends=1 is the still kernel's span test (lut3d_span.inc): words 0, 2, 5 and 7 and the ends' chroma. The live
@ walk keeps the sum over all words, the rule its frame budget was measured with (lut3d_rgb_delta_live).
.macro RGB_DELTA_WALK exact_quad, ends=0
    uxtb r12, r3
    sub r3, r3, r12, lsr #1     @ the luma lane sums in 1/128: half its rounding
    BIAS_WORD
    ENTER 3072
1:
    pld [r1, #128]
    DETECT8 r1, 3080, \ends
    bhi 3f
    LOOKUP_RGB r12
    APPLY8 "[sp, #8]", \exact_quad
    cmp r1, r2
    bne 1b
    b 9f
2:
    ldr r2, [sp, #8]
    cmp r1, r2
    bne 1b
    b 9f
    EDGES LOOKUP_RGB, 3076, \exact_quad, \ends
    LEAVE
.endm
