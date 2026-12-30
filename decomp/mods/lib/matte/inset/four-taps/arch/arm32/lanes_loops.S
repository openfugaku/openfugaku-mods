/* The pixel loops of xp4/lanes.c for a Cortex-A7 (ARMv7, ARM state, SIMD32; no VFP or NEON register is
 * touched). Each gives the bytes of its C model there; tests/test_lanes_arm.py compares both.
 *
 * A sum of two 16-bit lanes starts at ROUND: half a unit and 64 units, so that no lane goes below 0. The 64 units come off
 * again after the shift (uqsub16 stops at 0) and usat16 stops at 255, as matte_narrow() in ../../four_taps.h. */
#include "../../xp4/lanes_layout.h"

    .syntax unified
    .arm
    .text

    .equ    PAIRS, BAND / 2
    .equ    SAMPLES, SPAN * 4               @ bytes from one row pair's samples to the next one's
    .equ    KIND, PAIRS * SAMPLES           @ from Cb's to Cr's
    .equ    RESULTS, ENTRIES * 4            @ from a list to its first results, and on to the next row pair's
    .equ    LIST, RESULTS * (PAIRS + 1)
    .equ    AHEAD, 384                      @ bytes: about a tile of a source row, so its lines are here when the tile is due

    .macro  constant reg, value
    movw    \reg, #(\value) & 0xffff
    movt    \reg, #(\value) >> 16
    .endm

    .macro  begin name
    .section .text.\name, "ax", %progbits
    .global \name
    .type   \name, %function
    .align  5
\name:
    .endm

/* void FM_matteUnpack(const uint32_t *a, const uint32_t *b, uint32_t *luma, uint32_t *cb, uint32_t pairs) */
    .macro  two_pairs
    ldm     r0!, {r4, r5}                   @ Y0 Y1 Cb Cr
    ldm     r1!, {r6, r7}
    pkhbt   r8, r4, r6, lsl #16             @ Y0a Y1a Y0b Y1b
    pkhbt   r9, r5, r7, lsl #16
    pkhtb   r6, r6, r4, asr #16             @ Cba Cra Cbb Crb
    pkhtb   r7, r7, r5, asr #16
    uxtb16  r4, r8
    uxtb16  r5, r8, ror #8
    uxtb16  r10, r9
    uxtb16  r11, r9, ror #8
    stm     r2!, {r4, r5, r10, r11}
    uxtb16  r4, r6
    uxtb16  r5, r7
    strd    r4, r5, [r3], #8
    uxtb16  r8, r6, ror #8
    uxtb16  r9, r7, ror #8
    strd    r8, r9, [lr], #8
    .endm

    begin   FM_matteUnpack
    push    {r4-r11, lr}
    ldr     r12, [sp, #36]
    add     lr, r3, #KIND
    subs    r12, r12, #4
    blt     2f
1:  pld     [r0, #AHEAD]
    pld     [r1, #AHEAD]
    two_pairs
    two_pairs
    subs    r12, r12, #4
    bge     1b
2:  tst     r12, #2
    beq     3f
    two_pairs
3:  tst     r12, #1
    popeq   {r4-r11, pc}
    ldr     r4, [r0]
    ldr     r6, [r1]
    pkhbt   r8, r4, r6, lsl #16
    pkhtb   r6, r6, r4, asr #16
    uxtb16  r4, r8
    uxtb16  r5, r8, ror #8
    strd    r4, r5, [r2]
    uxtb16  r4, r6
    uxtb16  r5, r6, ror #8
    str     r4, [r3]
    str     r5, [lr]
    pop     {r4-r11, pc}
    .size   FM_matteUnpack, . - FM_matteUnpack

/* void FM_matteAcross(uint32_t *entry, const void *lane)
 * r0 entry, r1 lane, r2 ROUND, r3 mask, lr 64 units, r4-r7 the weights, r12 the samples of the row pair. */
    .macro  sample pair, last=0
    ldm     r12, {r8, r9, r10, r11}
    .if \last == 0
    add     r12, r12, #SAMPLES
    .endif
    mla     r8, r8, r4, r2
    mla     r8, r9, r5, r8
    mla     r8, r10, r6, r8
    mla     r8, r11, r7, r8
    .if \last
    ldr     r12, [r0, #4]                   @ the next entry
    .endif
    and     r8, r3, r8, lsr #7
    uqsub16 r8, r8, lr
    usat16  r8, #8, r8
    str     r8, [r0, #RESULTS * (\pair + 1)]
    .endm

    begin   FM_matteAcross
    push    {r4-r11, lr}
    constant r2, 0x20402040
    constant r3, 0x01ff01ff
    constant lr, 0x00400040
    ldr     r12, [r0]
    cmp     r12, #0
    popeq   {r4-r11, pc}
1:  uxtah   r7, r1, r12, ror #16
    uxtah   r12, r1, r12
    ldm     r7, {r4, r5, r6, r7}
    sample  0
    sample  1
    sample  2
    sample  3, 1
    add     r0, r0, #4
    cmp     r12, #0
    bne     1b
    pop     {r4-r11, pc}
    .size   FM_matteAcross, . - FM_matteAcross

/* void FM_matteColumns(const struct list *lists, uint32_t *column, uint32_t pairs)
 * r0 luma, r3 Cb, r12 Cr results. */
    .macro  row_pair pair, first, second
    ldr     \first, [r0, #RESULTS * \pair]
    ldr     r8, [r0, #RESULTS * \pair + 4]
    ldr     \second, [r3, #RESULTS * \pair]
    ldr     r9, [r12, #RESULTS * \pair]
    orr     r8, \first, r8, lsl #8          @ Y0a Y1a Y0b Y1b
    orr     r9, \second, r9, lsl #8         @ Cba Cra Cbb Crb
    pkhbt   \first, r8, r9, lsl #16
    pkhtb   \second, r9, r8, asr #16
    .endm

    begin   FM_matteColumns
    push    {r4-r9, lr}
    add     r0, r0, #RESULTS
    add     r3, r0, #LIST
    add     r12, r3, #LIST
1:  row_pair 0, r4, r5
    row_pair 1, r6, r7
    stmib   r1!, {r4, r5, r6, r7}           @ the word above the band's first row stays free
    row_pair 2, r4, r5
    row_pair 3, r6, r7
    stmib   r1!, {r4, r5, r6, r7}
    add     r0, r0, #8
    add     r3, r3, #4
    add     r12, r12, #4
    add     r1, r1, #COLUMN * 4 - 32
    subs    r2, r2, #1
    bne     1b
    pop     {r4-r9, pc}
    .size   FM_matteColumns, . - FM_matteColumns

/* void FM_matteDown(const uint32_t *column, uint32_t *out, const int32_t *weights, uint32_t pairs)
 * r4-r7 the weights, r2 ROUND, lr ROUND x 257. A whole word times its weight is the even bytes' product and 256 times
 * the odd bytes': r12 gathers whole words, r8 the odd bytes, and the even bytes' sum is r12 - 256 r8, exactly, since
 * everything is modulo 2^32. */
    .macro  photo_pair
    ldm     r0, {r8, r9, r10, r11}
    add     r0, r0, #COLUMN * 4
    mla     r12, r8, r4, lr
    uxtb16  r8, r8, ror #8
    mla     r8, r8, r4, r2
    mla     r12, r9, r5, r12
    uxtb16  r9, r9, ror #8
    mla     r8, r9, r5, r8
    mla     r12, r10, r6, r12
    uxtb16  r10, r10, ror #8
    mla     r8, r10, r6, r8
    mla     r12, r11, r7, r12
    uxtb16  r9, r11, ror #8
    ldrd    r10, r11, [sp]
    mla     r8, r9, r7, r8
    sub     r12, r12, r8, lsl #8
    and     r8, r10, r8, lsr #7
    and     r12, r10, r12, lsr #7
    uqsub16 r8, r8, r11
    uqsub16 r12, r12, r11
    usat16  r8, #8, r8
    usat16  r12, #8, r12
    orr     r12, r12, r8, lsl #8
    str     r12, [r1], #4
    .endm

    begin   FM_matteDown
    push    {r4-r11, lr}
    ldm     r2, {r4, r5, r6, r7}
    constant r2, 0x20402040
    constant lr, 0x60606040                 @ ROUND + (ROUND << 8), modulo 2^32
    constant r10, 0x01ff01ff
    constant r11, 0x00400040
    push    {r10, r11, r12, lr}
    subs    r3, r3, #2
    blt     2f
1:  photo_pair
    photo_pair
    subs    r3, r3, #2
    bge     1b
2:  tst     r3, #1
    beq     3f
    photo_pair
3:  add     sp, sp, #16
    pop     {r4-r11, pc}
    .size   FM_matteDown, . - FM_matteDown
