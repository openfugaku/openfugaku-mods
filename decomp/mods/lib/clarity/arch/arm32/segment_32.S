/* lib/clarity's whole segments of 32-, 16- and 8-pixel cells (16, 8 and 4 pixel pairs). 32-pixel cells are
 * the cell size of every still wider than 2448 pixels; smaller planes (an M or S still, an editor preview) take
 * 16- or 8-pixel cells (ARMv7, ARM state; clarity.c's segment() in C, which clarity.c checks these offsets
 * against):
 *
 *   void x70_clarity_row_32(unsigned int *words, unsigned int *end, const unsigned short *base, int below,
 *                           int wy, const struct x70_clarity_shot *shot)
 *   x70_clarity_row_16 and x70_clarity_row_8: the same arguments
 *
 * Every whole segment of a row in one call. With cell = 1 << shift, span = 2 cell and q = 2 shift + 10, the
 * segment's ends l0 and l1 are base[sx] (span - wy) + base[sx + below] wy; B is acc >> q at the first pair and
 * steps by step a pair. Each Y maps through gray[B][Y] (one row when B is one
 * code over the segment). At strengths 1 and 2 (shot->quiet at least 7) a segment whose lumas all lie within
 * shot->quiet of B at both ends is left as it is: every correction there is 0. Scheduled for the Cortex-R4: a load's result is used two instructions later or more,
 * and the plane's lines two segments ahead are preloaded (card 53: without it they were 0.125 demand refills a
 * pair). */
    .syntax unified
    .arm
    .text

    .equ QUIET, 24                      @ offsets in struct x70_clarity_shot
    .equ GRAY, 26140
    .equ QUIET_MIN, 7                   @ below it (strengths 3 to 5) the test costs more than it saves

    .macro quiet_group o, work          @ any luma of two pairs outside lo..hi (r9, lr): not quiet
    ldrd    r4, r5, [r0, #\o]
    uqsub8  r7, r4, lr
    uqsub8  r8, r9, r4
    orr     r7, r7, r8
    uqsub8  r8, r5, lr
    orr     r7, r7, r8
    uqsub8  r8, r9, r5
    orrs    r7, r7, r8
    bne     \work
    .endm

    .macro flat_group
    ldrd    r4, r5, [r0]
    uxtb    r7, r4
    uxtb    r8, r4, ror #8
    uxtb    r9, r5
    uxtb    lr, r5, ror #8
    ldrb    r7, [r6, r7]
    ldrb    r8, [r6, r8]
    ldrb    r9, [r6, r9]
    ldrb    lr, [r6, lr]
    bfi     r4, r7, #0, #8
    bfi     r4, r8, #8, #8
    bfi     r5, r9, #0, #8
    bfi     r5, lr, #8, #8
    strd    r4, r5, [r0], #8
    .endm

    .macro pass_group shift
    ldrd    r4, r5, [r0]
    and     r6, lr, r1, lsr #(2 * \shift + 2)  @ B << 8
    add     r1, r1, r2
    and     r8, lr, r1, lsr #(2 * \shift + 2)
    add     r1, r1, r2
    uxtab   r7, r6, r4, ror #8
    uxtab   r6, r6, r4
    uxtab   r9, r8, r5, ror #8
    uxtab   r8, r8, r5
    ldrb    r6, [r12, r6]
    ldrb    r7, [r12, r7]
    ldrb    r8, [r12, r8]
    ldrb    r9, [r12, r9]
    bfi     r4, r6, #0, #8
    bfi     r4, r7, #8, #8
    bfi     r5, r8, #0, #8
    bfi     r5, r9, #8, #8
    strd    r4, r5, [r0], #8
    .endm

    @ One kernel per cell size: shift 5, 4 or 3 (16, 8 or 4 pairs, 8, 4 or 2 groups of two pairs a segment).
    .macro row_kernel name, shift
    .global \name
    .type \name, %function
\name:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]               @ wy
    ldr     r12, [sp, #40]              @ shot
    ldr     r5, [r12, #QUIET]
    cmp     r5, #QUIET_MIN
    movlo   r5, #0                      @ 0: no quiet test
    push    {r1, r4, r5}                @ [sp] end, [sp, #4] wy, [sp, #8] quiet
    mov     r10, r3                     @ the lower cell row, bytes from the upper
    mov     r3, r2
    movw    r5, #GRAY
    ldrh    r6, [r3]
    ldrh    r7, [r3, r10]
    add     r12, r12, r5
    rsb     r7, r6, r7
    mul     r7, r7, r4
    add     r11, r7, r6, lsl #(\shift + 1)     @ l0
.Lsegment\@:
    ldrh    r6, [r3, #2]!
    ldrd    r8, r9, [sp, #4]            @ wy, quiet
    ldrh    r7, [r3, r10]
    pld     [r0, #128]                  @ the plane ahead, as main's rows
    pld     [r0, #160]
    lsl     r1, r11, #(\shift + 1)      @ l0 span
    rsb     r7, r6, r7
    add     r1, r1, #(1 << (2 * \shift + 9))  @ the rounding
    mul     r7, r7, r8
    add     r2, r7, r6, lsl #(\shift + 1)     @ l1
    sub     r2, r2, r11
    add     r11, r11, r2
    add     r1, r1, r2, lsl #1          @ acc
    lsl     r2, r2, #2                  @ step
    rsb     r6, r2, r2, lsl #(\shift - 1)     @ (pairs - 1) step
    add     r6, r6, r1                  @ acc at the last pair
    cmp     r9, #0
    bne     .Lquiet\@
.Lwork\@:
    eor     r6, r6, r1
    lsrs    r6, r6, #(2 * \shift + 10)
    bne     .Lpass\@
    lsr     r6, r1, #(2 * \shift + 10)
    add     r6, r12, r6, lsl #8         @ gray[B]
    .rept (1 << (\shift - 2))
    flat_group
    .endr
    ldr     r6, [sp]
    cmp     r0, r6
    bne     .Lsegment\@
    add     sp, sp, #12
    pop     {r4-r11, pc}

.Lpass\@:
    mvn     lr, #0xff
    .rept (1 << (\shift - 2))
    pass_group \shift
    .endr
    ldr     r6, [sp]
    cmp     r0, r6
    bne     .Lsegment\@
    add     sp, sp, #12
    pop     {r4-r11, pc}

.Lquiet\@:
    lsr     r7, r1, #(2 * \shift + 10)  @ B at both ends
    lsr     r8, r6, #(2 * \shift + 10)
    cmp     r7, r8
    movhi   lr, r8                      @ lr = min(B), r7 = max(B)
    movls   lr, r7
    movls   r7, r8
    add     lr, lr, r9                  @ hi = min(B) + quiet
    subs    r9, r7, r9                  @ lo = max(B) - quiet
    movmi   r9, #0
    cmp     lr, #255
    movhi   lr, #255
    cmp     r9, lr
    bhi     .Lwork\@
    orr     r9, r9, r9, lsl #8          @ lo in both luma bytes, 0 in the chroma bytes
    orr     lr, lr, lr, lsl #8          @ hi in both luma bytes, 255 in the chroma bytes
    orr     lr, lr, #0xff0000
    orr     lr, lr, #0xff000000
    .irp o, 0, 8, 16, 24, 32, 40, 48, 56
    .if \o < (1 << (\shift + 1))
    quiet_group \o, .Lwork\@
    .endif
    .endr
    add     r0, r0, #(1 << (\shift + 1))  @ every correction is 0: the segment is unchanged
    ldr     r6, [sp]
    cmp     r0, r6
    bne     .Lsegment\@
    add     sp, sp, #12
    pop     {r4-r11, pc}

    .size \name, .-\name
    .endm

    row_kernel x70_clarity_row_32, 5
    row_kernel x70_clarity_row_16, 4
    row_kernel x70_clarity_row_8, 3
