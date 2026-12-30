/* x70_leak_lit_glow(row, end, args): light_leaks.c's lit_pairs for a stretch of one glow (count 1), pairs
 * row..end-1 (end > row), after the expired maps when args->maps is set (plan->luma; cb and cr follow it). The X30
 * only (FM_LIGHT_LEAKS_R4): the same bytes as the C, scheduled for the Cortex-R4 (TRM ch. 14).
 *
 * Per pair, with u in Q24 << 4 (its top halfword is u >> 12):
 * - d2 = (u >> 12)^2 + v2 by SMLATT; the table index is USAT(d2 >> 15, 9 bits): past the edge (d2 >= 1) it is
 *   511, whose light is 0 (smoothstep(1 - d) is 0 for 1 - d < 64/4096, entries 504..511), and a light of 0 leaves
 *   the pixel as it was (each rounding term is below 65536), so no pair is tested or skipped.
 * - Lanes: A = Y0 | Cb << 16 and B = Cr | Y1 << 16 (UXTB16, or the four map bytes).
 * - Luma: SMLAWB/SMLAWT of ly << 15 by 2 (255 - Y) is ly (255 - Y) exactly; accumulated onto Y << 16 | dither its
 *   top halfword is the new Y.
 * - Chroma: sc = 255 - (Y0 + Y1) / 2 (UHSAX); SMLABB of the light by sc onto C << 16 | dither: the top halfword is
 *   C plus the change, clamped to 0..255 by USAT16 with the Y lane beside it; ORR of B's lanes << 8 packs the pair.
 * - Dither: n = mix(x ^ y) with one MUL; noise2's low halfword, (n * 0x297a2d39) >> 16, is SMULBT + SMLAWB.
 * Loop-invariant words live in the frame and are reloaded where a load dual-issues; both loops issue without a
 * stall in the TRM ch. 14 model. A step stores the pair before it: the first pair is worked before the loop, an odd
 * second one after it, then two pairs per loop with one pld 128 bytes ahead; the last pair is stored after.
 * Per pair (two-pair loop): 49.5 instructions, 35.5 cycles by that model (GCC's lit_pairs: 89 and 96); with the
 * maps 58.5 and 39.5 (GCC: 101). */
#if FM_LIGHT_LEAKS_R4
.syntax unified
.arm
.section .text.x70_leak_lit_glow,"ax"
.global x70_leak_lit_glow
.type x70_leak_lit_glow,%function
    @ struct lit_glow_args (light_leaks.c)
    .equ ARG_U, 0
    .equ ARG_DU, 4
    .equ ARG_V2, 8
    .equ ARG_NX, 12
    .equ ARG_NY, 16
    .equ ARG_Y, 20
    .equ ARG_CB, 24
    .equ ARG_CR, 28
    .equ ARG_MAPS, 32
    @ frame
    .equ END, 0
    .equ V2, 4
    .equ DU, 8
    .equ NY, 12
    .equ TB, 16
    .equ TR, 20
    .equ MAPS, 24
    .equ K1, 28                 @ 0x2c1b3c6d: the dither's first multiplier
    .equ K510, 32               @ 510 in each halfword: 2 (255 - Y) = K510 - 2 Y
    .equ K2, 36                 @ 0x297a2d39: noise2's multiplier
    .equ K55, 40                @ 0x5555: Cr's dither is noise2 ^ 0x5555
    .equ DNX, 44                @ 2 * 0x1f123bb5: the x hash's step per pair
    .equ FRAME, 48

    /* A step: in, r0 the pair, r1 u, r2 the x hash, r3 the Y table, r8 the pair's word, r9 v2, r10 the y hash, and
     * the pair before's Y0, Y1 and Cb, Cr sums in the top halfwords of r4, r5, r6, r7, which it stores; out, the
     * same for the next pair. In the two-pair loops `@ a` marks the first step's instructions, `@ b` the second's. */
x70_leak_lit_glow:
    push {r3-r11, lr}
    sub sp, sp, #FRAME
    ldr r4, [r2, #ARG_V2]
    ldr r5, [r2, #ARG_DU]
    ldr r6, [r2, #ARG_NY]
    ldr r7, [r2, #ARG_CB]
    ldr r8, [r2, #ARG_CR]
    ldr r9, [r2, #ARG_MAPS]
    stm sp, {r1, r4-r9}         @ END V2 DU NY TB TR MAPS
    movw r4, #0x3c6d
    movt r4, #0x2c1b
    movw r5, #0x01fe
    movt r5, #0x01fe
    movw r6, #0x2d39
    movt r6, #0x297a
    movw r7, #0x5555
    movw r8, #0x776a
    movt r8, #0x3e24
    add r10, sp, #K1
    stm r10, {r4-r8}            @ K1 K510 K2 K55 DNX
    ldr r1, [r2, #ARG_U]
    ldr r3, [r2, #ARG_Y]
    ldr r2, [r2, #ARG_NX]
    cmp r9, #0
    bne .Lexpired

    /* The first pair (nothing to store), then one step when an odd count is left. */
    ldr r10, [sp, #NY]
    ldr r9, [sp, #V2]
    ldr r4, [sp, #DU]
    eor r10, r2, r10
    smlatt r9, r1, r1, r9
    ldr r5, [sp, #K1]
    eor r10, r10, r10, lsr #15
    ldr r8, [r0]
    add r1, r1, r4
    ldr lr, [sp, #K510]
    usat r9, #9, r9, asr #15
    mul r10, r10, r5
    ldr r4, [sp, #K2]
    lsl r9, r9, #1
    uxtb16 r11, r8
    eor r10, r10, r10, lsr #12
    ldrh r5, [r3, r9]
    uxtb16 r8, r8, ror #24
    smulbt r7, r10, r4
    smlawb r7, r10, r4, r7
    pkhtb r6, r8, r10, asr #16
    lsl r5, r5, #15
    pkhbt r4, r10, r11, lsl #16
    ldr r10, [sp, #DNX]
    sub r12, lr, r11, lsl #1
    sub lr, lr, r8, lsl #1
    smlawb r4, r5, r12, r4
    smlawt r5, r5, lr, r6
    ldr lr, [sp, #K55]
    uhsax r12, r11, r8
    ldr r6, [sp, #TB]
    pkhbt r11, r7, r11
    eor r7, r7, lr
    ldr lr, [sp, #TR]
    add r0, r0, #4
    ldrsh r6, [r6, r9]
    add r2, r2, r10
    ldr r10, [sp, #NY]
    rsb r12, r12, #255
    ldrsh lr, [lr, r9]
    pkhbt r7, r7, r8, lsl #16
    smlabb r6, r6, r12, r11
    ldr r11, [sp, #END]
    smlabb r7, lr, r12, r7
    ldr r9, [sp, #V2]
    cmp r0, r11
    ldrne r8, [r0]
    beq .Llast
    sub r11, r11, r0
    tst r11, #4                 @ an odd count of pairs left: one step before the loop
    beq .Lplain_loop
    ldr lr, [sp, #K510]
    eor r10, r2, r10
    pkhtb r6, r6, r4, asr #16
    smlatt r9, r1, r1, r9
    ldr r4, [sp, #DU]
    uxtb16 r11, r8
    pkhtb r7, r7, r5, asr #16
    ldr r5, [sp, #K1]
    usat r9, #9, r9, asr #15
    eor r10, r10, r10, lsr #15
    lsl r9, r9, #1
    mul r10, r10, r5
    ldrh r5, [r3, r9]
    usat16 r7, #8, r7
    uxtb16 r8, r8, ror #24
    eor r10, r10, r10, lsr #12
    lsl r5, r5, #15
    usat16 r6, #8, r6
    orr r6, r6, r7, lsl #8
    str r6, [r0, #-4]
    add r1, r1, r4
    ldr r4, [sp, #K2]
    pkhtb r6, r8, r10, asr #16
    sub r12, lr, r11, lsl #1
    sub lr, lr, r8, lsl #1
    smulbt r7, r10, r4
    smlawb r7, r10, r4, r7
    pkhbt r4, r10, r11, lsl #16
    smlawb r4, r5, r12, r4
    smlawt r5, r5, lr, r6
    ldr r6, [sp, #TB]
    uhsax r12, r11, r8
    ldr r10, [sp, #DNX]
    pkhbt r11, r7, r11
    ldr lr, [sp, #K55]
    rsb r12, r12, #255
    ldrsh r6, [r6, r9]
    add r2, r2, r10
    ldr r10, [sp, #NY]
    eor r7, r7, lr
    ldr lr, [sp, #TR]
    add r0, r0, #4
    smlabb r6, r6, r12, r11
    ldr r11, [sp, #END]
    pkhbt r7, r7, r8, lsl #16
    ldrsh lr, [lr, r9]
    ldr r9, [sp, #V2]
    cmp r0, r11
    ldrne r8, [r0]
    smlabb r7, lr, r12, r7
    beq .Llast
.Lplain_loop:
    ldr lr, [sp, #K510]             @ a
    eor r10, r2, r10                @ a
    smlatt r9, r1, r1, r9           @ a
    eor r10, r10, r10, lsr #15      @ a
    pkhtb r7, r7, r5, asr #16       @ a
    ldr r5, [sp, #K1]               @ a
    pkhtb r6, r6, r4, asr #16       @ a
    ldr r4, [sp, #DU]               @ a
    usat r9, #9, r9, asr #15        @ a
    usat16 r7, #8, r7               @ a
    mul r10, r10, r5                @ a
    lsl r9, r9, #1                  @ a
    usat16 r6, #8, r6               @ a
    eor r10, r10, r10, lsr #12      @ a
    ldrh r5, [r3, r9]               @ a
    add r1, r1, r4                  @ a
    ldr r4, [sp, #K2]               @ a
    uxtb16 r11, r8                  @ a
    uxtb16 r8, r8, ror #24          @ a
    lsl r5, r5, #15                 @ a
    orr r6, r6, r7, lsl #8          @ a
    smulbt r7, r10, r4              @ a
    smlawb r7, r10, r4, r7          @ a
    str r6, [r0, #-4]               @ a
    pkhbt r4, r10, r11, lsl #16     @ a
    pkhtb r6, r8, r10, asr #16      @ a
    ldr r10, [sp, #DNX]             @ a
    sub r12, lr, r11, lsl #1        @ a
    sub lr, lr, r8, lsl #1          @ a
    smlawb r4, r5, r12, r4          @ a
    smlawt r5, r5, lr, r6           @ a
    ldr lr, [sp, #K55]              @ a
    uhsax r12, r11, r8              @ a
    ldr r6, [sp, #TB]               @ a
    pkhbt r11, r7, r11              @ a
    add r2, r2, r10                 @ a
    ldr r10, [sp, #NY]              @ a
    rsb r12, r12, #255              @ a
    ldrsh r6, [r6, r9]              @ a
    eor r7, r7, lr                  @ a
    ldr lr, [sp, #TR]               @ a
    pkhbt r7, r7, r8, lsl #16       @ a
    ldr r8, [r0, #4]                @ a
    eor r10, r2, r10                @ b
    smlabb r6, r6, r12, r11         @ a
    ldrsh lr, [lr, r9]              @ a
    eor r10, r10, r10, lsr #15      @ b
    ldr r9, [sp, #V2]               @ a
    pkhtb r6, r6, r4, asr #16       @ b
    ldr r4, [sp, #DU]               @ b
    uxtb16 r11, r8                  @ b
    smlabb r7, lr, r12, r7          @ a
    smlatt r9, r1, r1, r9           @ b
    ldr lr, [sp, #K510]             @ b
    pkhtb r7, r7, r5, asr #16       @ b
    ldr r5, [sp, #K1]               @ b
    add r1, r1, r4                  @ b
    ldr r4, [sp, #K2]               @ b
    usat r9, #9, r9, asr #15        @ b
    usat16 r6, #8, r6               @ b
    mul r10, r10, r5                @ b
    lsl r9, r9, #1                  @ b
    uxtb16 r8, r8, ror #24          @ b
    eor r10, r10, r10, lsr #12      @ b
    ldrh r5, [r3, r9]               @ b
    usat16 r7, #8, r7               @ b
    sub r12, lr, r11, lsl #1        @ b
    orr r6, r6, r7, lsl #8          @ b
    smulbt r7, r10, r4              @ b
    str r6, [r0]                    @ b
    sub lr, lr, r8, lsl #1          @ b
    smlawb r7, r10, r4, r7          @ b
    pkhbt r4, r10, r11, lsl #16     @ b
    lsl r5, r5, #15                 @ b
    pkhtb r6, r8, r10, asr #16      @ b
    smlawb r4, r5, r12, r4          @ b
    smlawt r5, r5, lr, r6           @ b
    ldr r6, [sp, #TB]               @ b
    uhsax r12, r11, r8              @ b
    ldr lr, [sp, #K55]              @ b
    rsb r12, r12, #255              @ b
    ldr r10, [sp, #DNX]             @ b
    pkhbt r11, r7, r11              @ b
    ldrsh r6, [r6, r9]              @ b
    eor r7, r7, lr                  @ b
    pld [r0, #128]                  @ a
    ldr lr, [sp, #TR]               @ b
    add r0, r0, #8                  @ b
    smlabb r6, r6, r12, r11         @ b
    ldr r11, [sp, #END]             @ b
    pkhbt r7, r7, r8, lsl #16       @ b
    ldrsh lr, [lr, r9]              @ b
    add r2, r2, r10                 @ b
    ldr r10, [sp, #NY]              @ b
    cmp r0, r11                     @ b
    ldrne r8, [r0]                  @ b
    smlabb r7, lr, r12, r7          @ b
    ldr r9, [sp, #V2]               @ b
    bne .Lplain_loop                @ b
    b .Llast

    /* The same with the three maps applied first. */
.Lexpired:
    ldr r10, [sp, #NY]
    ldr r8, [r0]
    ldr r9, [sp, #V2]
    eor r10, r2, r10
    ldr r4, [sp, #DU]
    add r0, r0, #4
    ldr r5, [sp, #K1]
    eor r10, r10, r10, lsr #15
    smlatt r9, r1, r1, r9
    ldr lr, [sp, #MAPS]
    add r1, r1, r4
    mul r10, r10, r5
    uxtab r6, lr, r8, ror #16
    uxtab r4, lr, r8
    uxtab r5, lr, r8, ror #8
    ldrb r6, [r6, #256]
    add r8, lr, r8, lsr #24
    ldrb r4, [r4]
    usat r9, #9, r9, asr #15
    ldrb r5, [r5]
    eor r10, r10, r10, lsr #12
    ldrb r8, [r8, #512]
    lsl r9, r9, #1
    ldr lr, [sp, #K510]
    pkhbt r11, r4, r6, lsl #16
    ldr r4, [sp, #K2]
    pkhbt r8, r8, r5, lsl #16
    ldrh r5, [r3, r9]
    sub r12, lr, r11, lsl #1
    sub lr, lr, r8, lsl #1
    smulbt r7, r10, r4
    smlawb r7, r10, r4, r7
    lsl r5, r5, #15
    pkhbt r4, r10, r11, lsl #16
    pkhtb r6, r8, r10, asr #16
    smlawb r4, r5, r12, r4
    smlawt r5, r5, lr, r6
    ldr r6, [sp, #TB]
    uhsax r12, r11, r8
    ldr lr, [sp, #K55]
    pkhbt r11, r7, r11
    ldr r10, [sp, #DNX]
    rsb r12, r12, #255
    ldrsh r6, [r6, r9]
    eor r7, r7, lr
    ldr lr, [sp, #TR]
    add r2, r2, r10
    ldr r10, [sp, #NY]
    pkhbt r7, r7, r8, lsl #16
    smlabb r6, r6, r12, r11
    ldr r11, [sp, #END]
    ldrsh lr, [lr, r9]
    ldr r9, [sp, #V2]
    cmp r0, r11
    ldrne r8, [r0]
    smlabb r7, lr, r12, r7
    beq .Llast
    sub r11, r11, r0
    tst r11, #4
    beq .Lexpired_loop
    ldr lr, [sp, #MAPS]
    pkhtb r6, r6, r4, asr #16
    ldr r4, [sp, #DU]
    pkhtb r7, r7, r5, asr #16
    ldr r5, [sp, #K1]
    eor r10, r2, r10
    usat16 r7, #8, r7
    eor r10, r10, r10, lsr #15
    smlatt r9, r1, r1, r9
    mul r10, r10, r5
    add r1, r1, r4
    usat16 r6, #8, r6
    orr r6, r6, r7, lsl #8
    str r6, [r0, #-4]
    uxtab r4, lr, r8
    uxtab r6, lr, r8, ror #16
    uxtab r5, lr, r8, ror #8
    ldrb r4, [r4]
    add r8, lr, r8, lsr #24
    ldrb r6, [r6, #256]
    usat r9, #9, r9, asr #15
    ldrb r5, [r5]
    eor r10, r10, r10, lsr #12
    ldrb r8, [r8, #512]
    lsl r9, r9, #1
    ldr lr, [sp, #K510]
    pkhbt r11, r4, r6, lsl #16
    ldr r4, [sp, #K2]
    pkhbt r8, r8, r5, lsl #16
    ldrh r5, [r3, r9]
    sub r12, lr, r11, lsl #1
    sub lr, lr, r8, lsl #1
    smulbt r7, r10, r4
    smlawb r7, r10, r4, r7
    pkhbt r4, r10, r11, lsl #16
    lsl r5, r5, #15
    pkhtb r6, r8, r10, asr #16
    smlawb r4, r5, r12, r4
    smlawt r5, r5, lr, r6
    ldr r6, [sp, #TB]
    uhsax r12, r11, r8
    ldr lr, [sp, #K55]
    rsb r12, r12, #255
    ldr r10, [sp, #DNX]
    pkhbt r11, r7, r11
    ldrsh r6, [r6, r9]
    eor r7, r7, lr
    ldr lr, [sp, #TR]
    add r2, r2, r10
    ldr r10, [sp, #NY]
    add r0, r0, #4
    smlabb r6, r6, r12, r11
    ldr r11, [sp, #END]
    pkhbt r7, r7, r8, lsl #16
    ldrsh lr, [lr, r9]
    ldr r9, [sp, #V2]
    cmp r0, r11
    ldrne r8, [r0]
    smlabb r7, lr, r12, r7
    beq .Llast
.Lexpired_loop:
    ldr lr, [sp, #MAPS]             @ a
    pkhtb r6, r6, r4, asr #16       @ a
    ldr r4, [sp, #DU]               @ a
    pkhtb r7, r7, r5, asr #16       @ a
    ldr r5, [sp, #K1]               @ a
    eor r10, r2, r10                @ a
    usat16 r7, #8, r7               @ a
    usat16 r6, #8, r6               @ a
    eor r10, r10, r10, lsr #15      @ a
    smlatt r9, r1, r1, r9           @ a
    orr r6, r6, r7, lsl #8          @ a
    mul r10, r10, r5                @ a
    str r6, [r0, #-4]               @ a
    add r1, r1, r4                  @ a
    uxtab r6, lr, r8, ror #16       @ a
    uxtab r4, lr, r8                @ a
    uxtab r5, lr, r8, ror #8        @ a
    ldrb r6, [r6, #256]             @ a
    add r8, lr, r8, lsr #24         @ a
    ldrb r4, [r4]                   @ a
    usat r9, #9, r9, asr #15        @ a
    ldrb r5, [r5]                   @ a
    eor r10, r10, r10, lsr #12      @ a
    ldrb r8, [r8, #512]             @ a
    lsl r9, r9, #1                  @ a
    ldr lr, [sp, #K510]             @ a
    pkhbt r11, r4, r6, lsl #16      @ a
    ldr r4, [sp, #K2]               @ a
    pkhbt r8, r8, r5, lsl #16       @ a
    ldrh r5, [r3, r9]               @ a
    sub r12, lr, r11, lsl #1        @ a
    sub lr, lr, r8, lsl #1          @ a
    smulbt r7, r10, r4              @ a
    lsl r5, r5, #15                 @ a
    smlawb r7, r10, r4, r7          @ a
    pkhbt r4, r10, r11, lsl #16     @ a
    smlawb r4, r5, r12, r4          @ a
    pkhtb r6, r8, r10, asr #16      @ a
    smlawt r5, r5, lr, r6           @ a
    ldr lr, [sp, #K55]              @ a
    uhsax r12, r11, r8              @ a
    ldr r6, [sp, #TB]               @ a
    pkhbt r11, r7, r11              @ a
    ldr r10, [sp, #DNX]             @ a
    eor r7, r7, lr                  @ a
    ldr lr, [sp, #TR]               @ a
    rsb r12, r12, #255              @ a
    ldrsh r6, [r6, r9]              @ a
    add r2, r2, r10                 @ a
    ldr r10, [sp, #NY]              @ a
    pkhbt r7, r7, r8, lsl #16       @ a
    pld [r0, #128]                  @ a
    smlabb r6, r6, r12, r11         @ a
    ldrsh lr, [lr, r9]              @ a
    eor r10, r2, r10                @ b
    ldr r9, [sp, #V2]               @ a
    pkhtb r6, r6, r4, asr #16       @ b
    ldr r4, [sp, #DU]               @ b
    eor r10, r10, r10, lsr #15      @ b
    smlabb r7, lr, r12, r7          @ a
    ldr r8, [r0, #4]                @ a
    usat16 r6, #8, r6               @ b
    ldr lr, [sp, #MAPS]             @ b
    pkhtb r7, r7, r5, asr #16       @ b
    smlatt r9, r1, r1, r9           @ b
    ldr r5, [sp, #K1]               @ b
    usat16 r7, #8, r7               @ b
    add r1, r1, r4                  @ b
    orr r6, r6, r7, lsl #8          @ b
    str r6, [r0]                    @ b
    uxtab r4, lr, r8                @ b
    uxtab r6, lr, r8, ror #16       @ b
    mul r10, r10, r5                @ b
    ldrb r6, [r6, #256]             @ b
    uxtab r5, lr, r8, ror #8        @ b
    ldrb r4, [r4]                   @ b
    add r8, lr, r8, lsr #24         @ b
    ldr lr, [sp, #K510]             @ b
    usat r9, #9, r9, asr #15        @ b
    ldrb r5, [r5]                   @ b
    pkhbt r11, r4, r6, lsl #16      @ b
    ldr r4, [sp, #K2]               @ b
    lsl r9, r9, #1                  @ b
    ldrb r8, [r8, #512]             @ b
    eor r10, r10, r10, lsr #12      @ b
    sub r12, lr, r11, lsl #1        @ b
    pkhbt r8, r8, r5, lsl #16       @ b
    smulbt r7, r10, r4              @ b
    ldrh r5, [r3, r9]               @ b
    pkhtb r6, r8, r10, asr #16      @ b
    sub lr, lr, r8, lsl #1          @ b
    smlawb r7, r10, r4, r7          @ b
    lsl r5, r5, #15                 @ b
    pkhbt r4, r10, r11, lsl #16     @ b
    smlawb r4, r5, r12, r4          @ b
    smlawt r5, r5, lr, r6           @ b
    ldr r6, [sp, #TB]               @ b
    uhsax r12, r11, r8              @ b
    ldr lr, [sp, #K55]              @ b
    pkhbt r11, r7, r11              @ b
    ldr r10, [sp, #DNX]             @ b
    rsb r12, r12, #255              @ b
    ldrsh r6, [r6, r9]              @ b
    eor r7, r7, lr                  @ b
    ldr lr, [sp, #TR]               @ b
    add r2, r2, r10                 @ b
    ldr r10, [sp, #NY]              @ b
    add r0, r0, #8                  @ b
    smlabb r6, r6, r12, r11         @ b
    ldr r11, [sp, #END]             @ b
    pkhbt r7, r7, r8, lsl #16       @ b
    ldrsh lr, [lr, r9]              @ b
    ldr r9, [sp, #V2]               @ b
    cmp r0, r11                     @ b
    ldrne r8, [r0]                  @ b
    smlabb r7, lr, r12, r7          @ b
    bne .Lexpired_loop              @ b

    /* Store the last pair. */
.Llast:
    pkhtb r6, r6, r4, asr #16
    pkhtb r7, r7, r5, asr #16
    usat16 r6, #8, r6
    usat16 r7, #8, r7
    orr r6, r6, r7, lsl #8
    str r6, [r0, #-4]
    add sp, sp, #FRAME
    pop {r3-r11, pc}
.size x70_leak_lit_glow, .-x70_leak_lit_glow

/* x70_leak_expired_pairs(row, end, maps): light_leaks.c's expired_pairs, pairs row..end-1 (none when end is row):
 * each byte through its map (maps = plan->luma, cb 256 and cr 512 bytes on). An odd pair first, then two pairs a
 * loop with the next two words loaded at its end and one pld: 15 instructions and 10.5 cycles a pair by the issue
 * model (the C loop: 18 and 19). */
.section .text.x70_leak_expired_pairs,"ax"
.global x70_leak_expired_pairs
.type x70_leak_expired_pairs,%function
x70_leak_expired_pairs:
    cmp r0, r1
    bxeq lr
    push {r4-r11, lr}
    mov r3, r2
    sub r2, r1, r0
    tst r2, #4
    beq 1f
    ldr r4, [r0]
    uxtab r7, r3, r4, ror #8
    uxtab r6, r3, r4
    uxtab r8, r3, r4, ror #16
    ldrb r7, [r7]
    add r9, r3, r4, lsr #24
    ldrb r6, [r6]
    ldrb r8, [r8, #256]
    ldrb r9, [r9, #512]
    orr r6, r6, r7, lsl #8
    orr r6, r6, r8, lsl #16
    orr r6, r6, r9, lsl #24
    str r6, [r0], #4
    cmp r0, r1
    beq 2f
1:
    ldr r4, [r0]
    ldr r5, [r0, #4]
.Lmaps_loop:
    uxtab r7, r3, r4, ror #8
    uxtab r6, r3, r4
    uxtab r8, r3, r4, ror #16
    ldrb r7, [r7]
    uxtab r11, r3, r5, ror #8
    ldrb r6, [r6]
    uxtab r10, r3, r5
    ldrb r8, [r8, #256]
    add r9, r3, r4, lsr #24
    ldrb r11, [r11]
    uxtab r12, r3, r5, ror #16
    ldrb r10, [r10]
    add lr, r3, r5, lsr #24
    ldrb r9, [r9, #512]
    orr r6, r6, r7, lsl #8
    ldrb r12, [r12, #256]
    orr r6, r6, r8, lsl #16
    ldrb lr, [lr, #512]
    orr r10, r10, r11, lsl #8
    orr r6, r6, r9, lsl #24
    str r6, [r0]
    orr r10, r10, r12, lsl #16
    orr r10, r10, lr, lsl #24
    str r10, [r0, #4]
    add r0, r0, #8
    cmp r0, r1
    pld [r0, #128]
    ldrne r4, [r0]
    ldrne r5, [r0, #4]
    bne .Lmaps_loop
2:
    pop {r4-r11, pc}
.size x70_leak_expired_pairs, .-x70_leak_expired_pairs
#endif
