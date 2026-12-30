/* Extraction of one sampled row over full cells (ARMv7-R, ARM state).
 *
 *   void x70_halo_extract_row(const unsigned int *row, unsigned int *sum_e,
 *                             unsigned int *sum_b, unsigned int cells,
 *                             unsigned int words, const unsigned int *table)
 *
 * For each of `cells` cells of `words` Y0 Y1 Cb Cr words (even, >= 2): the
 * low table halves accumulate linear luma unchanged. High halves accumulate
 * excess weighted by pair chroma distance from neutral (Q8, 64..256).
 * Each sum stays below 2^16 for words <= 32. Partial cells use the same
 * integer definition in halation.c; the host fixture mirrors this assembly. */
    .syntax unified
    .arm
    .text

    @ Pair chroma distance: neutral = 256, saturated = at least 64.
    .macro chroma data
    ubfx    r11, \data, #16, #8
    lsr     r12, \data, #24
    sub     r11, r11, #128
    sub     r12, r12, #128
    cmp     r11, #0
    rsblt   r11, r11, #0
    cmp     r12, #0
    rsblt   r12, r12, #0
    cmp     r11, r12
    movlt   r11, r12
    rsb     r11, r11, #128
    lsl     r11, r11, #1
    cmp     r11, #64
    movlt   r11, #64
    .endm

#if FM_HALATION_EVEN
    @ The even rule (extract_cell.h): r7 the excess weighed pair by pair, r8 both table halves as they are, r9 every two
    @ words' entries, ORed: from 2^25 the row has a light in it. Else the middle pair's chroma weighs the whole excess.
    .macro two_words
    mov     r6, #0
    one_word
    one_word
    add     r8, r8, r6
    orr     r9, r9, r6
    .endm
    .macro one_word
    ldr     r3, [r0], #4
    uxtb    r10, r3
    ldr     r10, [r4, r10, lsl #2]
    ubfx    lr, r3, #8, #8
    ldr     lr, [r4, lr, lsl #2]
    add     r6, r6, r10
    add     r6, r6, lr
    orr     r11, r10, lr
    lsrs    r11, r11, #16
    beq     .Lzero_excess\@
    chroma  r3
    lsr     r10, r10, #16
    mul     r10, r11, r10
    add     r7, r7, r10, lsr #8
    lsr     lr, lr, #16
    mul     lr, r11, lr
    add     r7, r7, lr, lsr #8
.Lzero_excess\@:
    .endm

    .global x70_halo_extract_row
    .type x70_halo_extract_row, %function
x70_halo_extract_row:
    push    {r3-r11, lr}                @ the cells left are at sp
    ldr     r5, [sp, #40]               @ words per cell
    ldr     r4, [sp, #44]               @ table
    cmp     r3, #0
    beq     3f
1:  pld     [r0, #128]
    mov     r7, #0
    mov     r8, #0
    mov     r9, #0
    push    {r5}
2:  two_words
    subs    r5, r5, #2
    bne     2b
    pop     {r5}
    cmp     r9, #0x2000000
    bhs     4f
    sub     r3, r0, r5, lsl #1          @ the middle pair
    ldr     r3, [r3]
    chroma  r3
    lsr     r7, r8, #16
    mul     r7, r11, r7
    lsr     r7, r7, #8
4:  ldr     r10, [r1]
    add     r10, r10, r7
    str     r10, [r1], #4
    ldr     r10, [r2]
    uxth    r8, r8
    add     r10, r10, r8
    str     r10, [r2], #4
    ldr     r3, [sp]
    subs    r3, r3, #1
    str     r3, [sp]
    bne     1b
3:  pop     {r3-r11, pc}
#else
    @ Keep brightness for every pair; zero excess needs no chroma weighting.
    @ r10/lr hold the two table entries; chroma only clobbers r11/r12.
    .macro extract data
    uxtb    r10, \data
    ldr     r10, [r4, r10, lsl #2]
    ubfx    lr, \data, #8, #8
    ldr     lr, [r4, lr, lsl #2]
    uxth    r12, r10
    add     r7, r7, r12
    uxth    r12, lr
    add     r7, r7, r12
    orr     r11, r10, lr
    lsrs    r11, r11, #16
    beq     .Lzero_excess\@
    chroma  \data
    lsr     r10, r10, #16
    mul     r10, r11, r10
    lsr     r10, r10, #8
    add     r7, r7, r10, lsl #16
    lsr     lr, lr, #16
    mul     lr, r11, lr
    lsr     lr, lr, #8
    add     r7, r7, lr, lsl #16
.Lzero_excess\@:
    .endm

    .global x70_halo_extract_row
    .type x70_halo_extract_row, %function
x70_halo_extract_row:
    push    {r4-r11, lr}
    ldr     r5, [sp, #36]           @ words per cell
    ldr     r4, [sp, #40]           @ table
    cmp     r3, #0
    beq     3f
1:  pld     [r0, #128]              @ the row four lines ahead
    mov     r7, #0
    mov     r6, r5
2:  ldm     r0!, {r8, r9}
    extract r8
    extract r9
    subs    r6, r6, #2
    bne     2b
    ldr     r10, [r1]
    add     r10, r10, r7, lsr #16
    str     r10, [r1], #4
    uxth    r7, r7
    ldr     r10, [r2]
    add     r10, r10, r7
    str     r10, [r2], #4
    subs    r3, r3, #1
    bne     1b
3:  pop     {r4-r11, pc}
#endif
    .size x70_halo_extract_row, . - x70_halo_extract_row
