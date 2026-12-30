/* HALATION's two pixel loops for a Cortex-A7 (ARMv7, ARM state, SIMD32; no VFP or NEON register is touched), used by
 * halation_lanes.c. Each gives the bytes of the plain loop it stands in for (extract_row.S, pairs.S); the C models
 * of both are in halation_lanes.c and tests/test_lanes.py compares all of them.
 *
 *   void FM_haloExtractRow(const u32 *row, u32 *sum_e, u32 *sum_b, u32 cells, u32 words, const u32 *table)
 *
 * x70_halo_extract_row's arguments and sums. A cell row without a code above the threshold only adds its linear luma:
 * the table's whole entries are summed (each half stays below 2^16 for 32 words) and a high half of 0 proves there was
 * no excess. Any other cell is taken again with the pair chroma weight, and so are the cells after it until one has
 * no excess, so a bright area costs the plain loop and not both.
 *
 * With FM_HALATION_EVEN (extract_cell.h) the light starts far lower, at codes a whole sky has, and only a cell row with a
 * light in it is taken again. r12 gathers the sums of every four samples: while it stays below 2^25 there is none, and
 * the excess summed is weighed once, by the middle pair's chroma. After a row taken again the next cell's first pair
 * tells whether that one is as bright, so clipped white costs the plain loop and not both. */
    .syntax unified
    .arm
    .text

#if FM_HALATION_EVEN
    .macro  fast_two
    ldm     r0!, {r7, r8}
    uxtb    r9, r7
    ubfx    r7, r7, #8, #8
    uxtb    r10, r8
    ubfx    r8, r8, #8, #8
    ldr     r9, [r4, r9, lsl #2]
    ldr     r7, [r4, r7, lsl #2]
    ldr     r10, [r4, r10, lsl #2]
    ldr     r8, [r4, r8, lsl #2]
    add     r9, r9, r7
    add     r10, r10, r8
    add     r9, r9, r10
    add     r6, r6, r9
    orr     r12, r12, r9
    .endm
#else
    .macro  fast_two
    ldm     r0!, {r7, r8}
    uxtb    r9, r7
    ubfx    r10, r7, #8, #8
    uxtb    r11, r8
    ubfx    r12, r8, #8, #8
    ldr     r9, [r4, r9, lsl #2]
    ldr     r10, [r4, r10, lsl #2]
    ldr     r11, [r4, r11, lsl #2]
    ldr     r12, [r4, r12, lsl #2]
    add     r6, r6, r9
    add     r6, r6, r10
    add     r6, r6, r11
    add     r6, r6, r12
    .endm
#endif

    @ One pair with its chroma weight, as extract_row.S: 256 - 2 max(|Cb - 128|, |Cr - 128|), at least 64.
    .macro  weighted data
    uxtb    r10, \data
    ldr     r10, [r4, r10, lsl #2]
    ubfx    lr, \data, #8, #8
    ldr     lr, [r4, lr, lsl #2]
    uxtah   r7, r7, r10
    uxtah   r7, r7, lr
    orr     r11, r10, lr
    lsrs    r11, r11, #16
    beq     .Ldark\@
    ubfx    r11, \data, #16, #8
    subs    r11, r11, #128
    rsbmi   r11, r11, #0
    lsr     r12, \data, #24
    subs    r12, r12, #128
    rsbmi   r12, r12, #0
    cmp     r11, r12
    movlt   r11, r12
    rsb     r11, r11, #128
    lsl     r11, r11, #1
    cmp     r11, #64
    movlt   r11, #64
    lsr     r10, r10, #16
    mul     r10, r11, r10
    lsr     r10, r10, #8
    add     r7, r7, r10, lsl #16
    lsr     lr, lr, #16
    mul     lr, r11, lr
    lsr     lr, lr, #8
    add     r7, r7, lr, lsl #16
.Ldark\@:
    .endm

    .global FM_haloExtractRow
    .type   FM_haloExtractRow, %function
    .align  2
FM_haloExtractRow:
    push    {r4-r11, lr}
    ldr     r5, [sp, #36]               @ words per cell
    ldr     r4, [sp, #40]               @ table
    cmp     r3, #0
    beq     .Lextracted
#if FM_HALATION_EVEN
    mov     r12, #0
#endif
.Lcell:
    pld     [r0, #128]
    mov     r6, #0
    mov     lr, r5
    tst     r5, #2
    addne   lr, lr, #2
    bne     .Lhalf
.Lfour:
    fast_two
.Lhalf:
    fast_two
    subs    lr, lr, #4
    bgt     .Lfour
    cmp     r6, #0x10000
#if FM_HALATION_EVEN
    bhs     .Lbright
#else
    subhs   r0, r0, r5, lsl #2
    bhs     .Lagain
#endif
    ldr     r9, [r2]
    add     r9, r9, r6
    str     r9, [r2], #4
    add     r1, r1, #4
    subs    r3, r3, #1
    bne     .Lcell
.Lextracted:
    pop     {r4-r11, pc}
#if FM_HALATION_EVEN
.Lbright:
    cmp     r12, #0x2000000
    subhs   r0, r0, r5, lsl #2
    bhs     .Lagain
    sub     r7, r0, r5, lsl #1          @ the middle pair
    ldr     r7, [r7]
    ubfx    r11, r7, #16, #8
    subs    r11, r11, #128
    rsbmi   r11, r11, #0
    lsr     r12, r7, #24
    subs    r12, r12, #128
    rsbmi   r12, r12, #0
    cmp     r11, r12
    movlt   r11, r12
    rsb     r11, r11, #128
    lsl     r11, r11, #1
    cmp     r11, #64
    movlt   r11, #64
    mov     r12, #0
    lsr     r10, r6, #16
    mul     r10, r11, r10
    ldr     r9, [r1]
    add     r9, r9, r10, lsr #8
    str     r9, [r1], #4
    ldr     r9, [r2]
    uxtah   r9, r9, r6
    str     r9, [r2], #4
    subs    r3, r3, #1
    bne     .Lcell
    pop     {r4-r11, pc}
#endif
.Lagain:
    pld     [r0, #128]
    mov     r7, #0
    mov     r6, r5
1:  ldm     r0!, {r8, r9}
    weighted r8
    weighted r9
    subs    r6, r6, #2
    bne     1b
    ldr     r10, [r1]
    add     r10, r10, r7, lsr #16
    str     r10, [r1], #4
    ldr     r10, [r2]
    uxtah   r10, r10, r7
    str     r10, [r2], #4
    subs    r3, r3, #1
    beq     .Lextracted
#if FM_HALATION_EVEN
    ldr     r8, [r0]
    uxtb    r10, r8
    ldr     r10, [r4, r10, lsl #2]
    ubfx    r11, r8, #8, #8
    ldr     r11, [r4, r11, lsl #2]
    add     r10, r10, r11
    cmp     r10, #0x2000000
    bhs     .Lagain
    mov     r12, #0
#else
    cmp     r7, #0x10000
    bhs     .Lagain
#endif
    b       .Lcell
    .size   FM_haloExtractRow, . - FM_haloExtractRow

/*   void FM_haloTile(u32 *row, u32 stride, u32 rows, u32 pairs, const struct FM_HaloLight *light, struct tile_walk *w)
 *
 * x70_halo_tile's walks and bytes, with less work per pair:
 *   - the dither (xh ^ yh) folded is fold(xh) ^ fold(yh): fold(xh) is the same for every row of the tile, so it is
 *     worked out once into light->dither, a 256-byte block on a 256-byte boundary, filled at its end: the pair loop
 *     is over when the read pointer reaches the boundary, and needs no counter;
 *   - light->added is the add table turned round, [code][Y], so an index is one uxtab and one shifted load;
 *   - b and c carry the 32768 of their rounding, so a multiply-accumulate takes the tint from their top halves. */
    .equ    V, 0
    .equ    CARRY, 64
    .equ    WB, 76
    .equ    WXH, 108
    .equ    WYH, 112
    .equ    WSKIP, 116
    @ frame
    .equ    SB, 0
    .equ    SR, 4
    .equ    YF, 8
    .equ    ROW, 12
    .equ    STRIDE, 16
    .equ    ROWS, 20
    .equ    TW, 24
    .equ    DITHER, 28
    .equ    FRAME, 36
    .equ    ARGS, FRAME + 36

    @ The four words at r12 stepped once (v0 += v1, v1 += v2, v2 += v3); the old v0 >> \out in \out.
    .macro  stepped out
    ldm     r12, {r7, r8, r9, r10}
    asr     \out, r7, \out
    add     r7, r7, r8
    add     r8, r8, r9
    add     r9, r9, r10
    stm     r12, {r7, r8, r9}
    add     r12, r12, #16
    .endm

    .global FM_haloTile
    .type   FM_haloTile, %function
    .align  2
FM_haloTile:
    cmp     r2, #0
    cmpne   r3, #0
    bxeq    lr
    push    {r4-r11, lr}
    sub     sp, sp, #FRAME
    str     r0, [sp, #ROW]
    str     r1, [sp, #STRIDE]
    str     r2, [sp, #ROWS]
    ldr     r12, [sp, #ARGS]            @ light
    ldr     r11, [sp, #ARGS + 4]        @ w
    str     r11, [sp, #TW]
    ldm     r12, {r2, r12}              @ added, dither
    add     r12, r12, #256
    sub     r12, r12, r3, lsl #3
    str     r12, [sp, #DITHER]
    ldr     r9, [r11, #WXH]
    movw    r10, #0x3bb5
    movt    r10, #0x1f12
1:  eor     r4, r9, r9, lsr #16
    uxth    r4, r4
    add     r9, r9, r10
    eor     r5, r9, r9, lsr #16
    uxth    r5, r5
    add     r9, r9, r10
    stm     r12!, {r4, r5}
    subs    r3, r3, #1
    bne     1b
.Lrow:
    ldr     r12, [sp, #TW]
    add     r11, r12, #CARRY
    ldm     r11, {r4, r5, r6}
    mov     r3, #0
    stepped r3                          @ h0
    stepped r4                          @ h1
    stepped r5                          @ h2
    stepped r6                          @ h3
    add     r12, r12, #WB - CARRY
    ldm     r12, {r0, r1, r7, r8, r9, r10, r11, lr}     @ b, sb, c, sr, db, dsb, dc, dsr
    str     r1, [sp, #SB]
    str     r8, [sp, #SR]
    add     r9, r9, r0
    add     r10, r10, r1
    add     r11, r11, r7
    add     lr, lr, r8
    stm     r12, {r9, r10, r11, lr}
    add     r8, r7, #32768              @ c
    add     r7, r0, #32768              @ b
    ldr     r9, [r12, #WYH - WB]
    movw    r10, #0x6495
    movt    r10, #0x5f35
    add     r10, r9, r10
    str     r10, [r12, #WYH - WB]
    eor     r9, r9, r9, lsr #16
    uxth    r9, r9
    str     r9, [sp, #YF]
    ldr     r11, [r12, #WSKIP - WB]
    cmp     r11, #0
    bne     .Lskip
.Lpairs:
    ldr     r0, [sp, #ROW]
    ldr     r1, [sp, #DITHER]
    pld     [r0, #64]                   @ the next tile's pixels of this row
.Lpair:
    ldm     r1!, {r9, r10}              @ the two pixels' folded x hash
    ldr     r12, [sp, #YF]
    ldr     lr, [r0], #4                @ Y0 Y1 Cb Cr
    eor     r9, r9, r12
    eor     r10, r10, r12
    add     r9, r9, r3, asr #7
    usat    r9, #8, r9, asr #16         @ code 0
    add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    add     r10, r10, r3, asr #7
    usat    r10, #8, r10, asr #16       @ code 1
    add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    uxtab   r11, r2, lr
    ldrb    r9, [r11, r9, lsl #8]       @ d0
    uxtab   r12, r2, lr, ror #8
    ldrb    r10, [r12, r10, lsl #8]     @ d1
    adds    r11, r9, r10                @ sum
    beq     .Lnext
    add     r9, lr, r9                  @ Y + d never carries: the table stops at code 255
    add     r9, r9, r10, lsl #8
    mov     r12, #256
    smlabt  r10, r11, r7, r12           @ sum * Cb tint + 256
    smlabt  r11, r11, r8, r12
    uxtb    r12, lr, ror #16
    add     r10, r12, r10, asr #9
    usat    r10, #8, r10
    lsr     r12, lr, #24
    add     r11, r12, r11, asr #9
    usat    r11, #8, r11
    orr     r10, r10, r11, lsl #8
    pkhbt   r9, r9, r10, lsl #16
    str     r9, [r0, #-4]
.Lnext:
    ldrd    r10, r11, [sp, #SB]
    tst     r1, #255
    add     r7, r7, r10
    add     r8, r8, r11
    bne     .Lpair
    ldr     r0, [sp, #ROW]
    ldr     r10, [sp, #STRIDE]
    ldr     r11, [sp, #ROWS]
    add     r0, r0, r10
    subs    r11, r11, #1
    str     r0, [sp, #ROW]
    str     r11, [sp, #ROWS]
    bne     .Lrow
    add     sp, sp, #FRAME
    pop     {r4-r11, pc}
    @ The frame's left edge: pairs of the row before the first one written.
.Lskip:
    ldrd    r0, r1, [sp, #SB]
2:  add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    add     r7, r7, r0
    add     r8, r8, r1
    subs    r11, r11, #1
    bne     2b
    b       .Lpairs
    .size   FM_haloTile, . - FM_haloTile
