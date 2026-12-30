/* lib/films/toe's pair kernels (film_toe.h), ARMv7-R ARM state.
 *
 *   void film_toe_pairs(unsigned int *words, const unsigned int *end, const struct film_toe_table *table)
 *   void film_toe_gray_pairs(unsigned int *words, const unsigned int *end, const struct film_toe_table *table)
 *
 * The table is luma[256] (byte 0), chroma[256] (halfwords, byte 256). Each
 * Y0 Y1 Cb Cr word becomes luma[Y0] luma[Y1] and per chroma byte
 * usat8(((c - 128) k + 32896) >> 8), k = chroma[(Y0 + Y1) >> 1]: toe.c's
 * 128 + ((c - 128) k + 128 >> 8) saturated. Every pair is written; a pair
 * with both lumas outside [first, last] maps to itself (identity luma,
 * factor 256), so the bytes are toe.c's, which skips it.
 *
 * Per word: 19 instructions, two words a loop step. The gray kernel takes
 * four words at a time when all four are at neutral chroma: per word uxtb,
 * two ldrb (Y1's through luma - 0x808000 indexed by the word >> 8, which is
 * 0x808000 + Y1) and two bfi. Any other group of four takes the per-word
 * path, which is exact for gray words too. */
    .syntax unified
    .arm
    .text

    .equ CHROMA, 256

    /* One word at r0 through the toe, r0 += 4. r2 luma, r3 chroma,
     * r11 32896; clobbers r4-r9, r12. */
    .macro toe_word
    ldr     r4, [r0]
    uxtb    r5, r4
    ubfx    r6, r4, #8, #8
    add     r7, r5, r6
    bic     r7, r7, #1
    ldrh    r7, [r3, r7]                    @ k
    ubfx    r8, r4, #16, #8                 @ Cb
    ldrb    r5, [r2, r5]
    lsr     r9, r4, #24                     @ Cr
    ldrb    r6, [r2, r6]
    sub     r12, r11, r7, lsl #7            @ 32896 - 128 k
    mla     r8, r7, r8, r12
    mla     r9, r7, r9, r12
    orr     r5, r5, r6, lsl #8
    usat    r8, #8, r8, asr #8
    usat    r9, #8, r9, asr #8
    orr     r5, r5, r8, lsl #16
    orr     r5, r5, r9, lsl #24
    str     r5, [r0], #4
    .endm

    .global film_toe_pairs
    .type film_toe_pairs, %function
film_toe_pairs:
    cmp     r0, r1
    bxeq    lr
    push    {r4-r11, lr}
    add     r3, r2, #CHROMA
    movw    r11, #32896
    sub     r12, r1, r0
    tst     r12, #4                         @ an odd count enters at the loop's second word
    bne     2f
1:  pld     [r0, #128]                      @ the plane four lines ahead
    toe_word
2:  toe_word
    cmp     r0, r1
    bne     1b
    pop     {r4-r11, pc}
    .size film_toe_pairs, . - film_toe_pairs

    .global film_toe_gray_pairs
    .type film_toe_gray_pairs, %function
film_toe_gray_pairs:
    push    {r4-r11, lr}
    sub     lr, r2, #0x800000
    sub     lr, lr, #0x8000                 @ luma - 0x808000
    sub     r1, r1, #12                     @ four words while r0 < end - 12
    movw    r3, #0x8080                     @ (r3, r11: toe_word's chroma and 32896 on the color path)
    b       3f
    /* Four words at neutral chroma. */
2:  pld     [r0, #128]
    ldm     r0, {r4-r7}
    cmp     r3, r4, lsr #16
    cmpeq   r3, r5, lsr #16
    cmpeq   r3, r6, lsr #16
    cmpeq   r3, r7, lsr #16
    bne     5f
    uxtb    r8, r4
    ldrb    r9, [lr, r4, lsr #8]
    uxtb    r12, r5
    ldrb    r8, [r2, r8]
    ldrb    r11, [lr, r5, lsr #8]
    ldrb    r12, [r2, r12]
    bfi     r4, r9, #8, #8
    uxtb    r9, r6
    bfi     r4, r8, #0, #8
    ldrb    r8, [lr, r6, lsr #8]
    bfi     r5, r11, #8, #8
    ldrb    r9, [r2, r9]
    bfi     r5, r12, #0, #8
    uxtb    r12, r7
    ldrb    r11, [lr, r7, lsr #8]
    bfi     r6, r8, #8, #8
    ldrb    r12, [r2, r12]
    bfi     r6, r9, #0, #8
    bfi     r7, r11, #8, #8
    bfi     r7, r12, #0, #8
    stm     r0!, {r4-r7}
3:  cmp     r0, r1
    blo     2b
    add     r1, r1, #12
    add     r3, r2, #CHROMA
    movw    r11, #32896
    b       6f
    /* Four words, one or more with color. */
5:  add     r3, r2, #CHROMA
    movw    r11, #32896
    str     r1, [sp, #-4]!
    add     r1, r0, #16
7:  toe_word
    cmp     r0, r1
    bne     7b
    ldr     r1, [sp], #4
    movw    r3, #0x8080
    b       3b
    /* The last words. */
4:  toe_word
6:  cmp     r0, r1
    bne     4b
    pop     {r4-r11, pc}
    .size film_toe_gray_pairs, . - film_toe_gray_pairs

    /* FM_CORE1_CODE (fm_mod_declarations.h): toe_pass.c's rows call both on core 1. */
    .pushsection .x70mod.core1_code, "a", %progbits
    .word film_toe_pairs, film_toe_gray_pairs
    .popsection
