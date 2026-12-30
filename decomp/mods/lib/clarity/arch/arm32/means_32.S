/* lib/clarity's cell sums of one tone tap row of 32-pixel cells (ARMv7, ARM state; clarity.c's row_cells_taps in C):
 *
 *   void x70_clarity_row_cells_taps(const unsigned int *row, unsigned int full, unsigned int *sums,
 *                                   unsigned int *cb, unsigned int *cr)
 *
 * Each of the `full` cells adds its eight sampled words' luma to sums[cx]. Its words 2 and 6 are also tone cell
 * cx's taps and its words 10 and 14 tone cell cx + 1's: their Cb join cb and their Cr join cr, a sum in each
 * half. */
    .syntax unified
    .arm
    .text

    .global x70_clarity_row_cells_taps
    .type x70_clarity_row_cells_taps, %function
x70_clarity_row_cells_taps:
    push    {r4-r11, lr}
    ldr     r12, [sp, #36]              @ cr
    mov     r9, #0                      @ the taps carried to the next tone cell: Cb
    mov     r10, #0                     @ and Cr
    mov     r11, #0
    cmp     r1, #0
    beq     2f
1:  pld     [r0, #192]                  @ as the cell means: the memory latency sets this loop's time
    pld     [r0, #224]
    ldr     r4, [r0]
    ldr     r5, [r0, #8]
    ldr     r6, [r0, #16]
    ldr     r7, [r0, #24]
    pkhbt   r4, r4, r5, lsl #16
    usad8   r8, r4, r11
    pkhbt   r4, r6, r7, lsl #16
    pkhtb   r5, r5, r7, asr #16         @ words 2 and 6: Cr Cb | Cr Cb
    usada8  r8, r4, r11, r8
    ldr     r4, [r3]
    ldr     r6, [r12]
    uxtb16  r7, r5
    uxtb16  r5, r5, ror #8
    add     r4, r4, r9
    add     r6, r6, r10
    add     r4, r4, r7
    add     r6, r6, r5
    str     r4, [r3], #4
    str     r6, [r12], #4
    ldr     r4, [r0, #32]
    ldr     r5, [r0, #40]
    ldr     r6, [r0, #48]
    ldr     r7, [r0, #56]
    add     r0, r0, #64
    pkhbt   r4, r4, r5, lsl #16
    usada8  r8, r4, r11, r8
    pkhbt   r4, r6, r7, lsl #16
    pkhtb   r5, r5, r7, asr #16         @ words 10 and 14
    usada8  r8, r4, r11, r8
    ldr     r4, [r2]
    uxtb16  r9, r5
    uxtb16  r10, r5, ror #8
    add     r4, r4, r8
    str     r4, [r2], #4
    subs    r1, r1, #1
    bne     1b
2:  ldr     r4, [r3]
    ldr     r6, [r12]
    add     r4, r4, r9
    add     r6, r6, r10
    str     r4, [r3]
    str     r6, [r12]
    pop     {r4-r11, pc}

    .size x70_clarity_row_cells_taps, .-x70_clarity_row_cells_taps
