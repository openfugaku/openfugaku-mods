/* HALATION's compositing loop (ARMv7, ARM state), byte for byte halation.c's C model of it:
 *
 *   void x70_halo_tile(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *add,
 *                      struct tile_walk *w)
 *
 * Per row: the luma walk h0 = v[0][0], hk = v[k][0] >> carry[k - 1], each v[k] stepped (v0 += v1,
 * v1 += v2, v2 += v3); the color b, c (then b += db, c += dc); `skip` pairs walked unwritten; then per
 * pair each pixel's light code clip8(((h0 >> 7) + dither) >> 16), h0 += h1, h1 += h2, h2 += h3 after
 * each; the dither (xh ^ yh) folded (n ^ n >> 16) & 65535, xh + 0x1f123bb5 for the second pixel; the
 * luma added add[Y][code]; with any added, (b + 32768) >> 16 (Cb) and (c + 32768) >> 16 (Cr) times the
 * sum, + 256, >> 9, onto each chroma, saturated; b, c step by sb, sr. After the row sb += dsb,
 * sr += dsr, yh + 0x5f356495. tests/test_host.py and the ARM checks compare it with the C.
 */
    .syntax unified
    .arm
    .text
    .global x70_halo_tile
    .type   x70_halo_tile, %function
    .align  2
    @ struct tile_walk
    .equ    V1, 16
    .equ    V2, 32
    .equ    V3, 48
    .equ    CARRY, 64
    .equ    WB, 76
    .equ    WSB, 80
    .equ    WC, 84
    .equ    WSR, 88
    .equ    WDB, 92
    .equ    WDSB, 96
    .equ    WDC, 100
    .equ    WDSR, 104
    .equ    WXH, 108
    .equ    WYH, 112
    .equ    WSKIP, 116
    @ frame
    .equ    SB, 0
    .equ    SR, 4
    .equ    C1, 8
    .equ    YH, 12
    .equ    C2, 16
    .equ    ROW, 20
    .equ    STRIDE, 24
    .equ    ROWS, 28
    .equ    PAIRS, 32
    .equ    TW, 36
    .equ    ARGS, 40 + 36                @ the stack arguments after the frame and the pushed registers

    .macro  stepv off
    add     r11, r12, #\off
    ldm     r11, {r7, r8, r9, r10}
    add     r7, r7, r8
    add     r8, r8, r9
    add     r9, r9, r10
    stm     r11, {r7, r8, r9}
    .endm

x70_halo_tile:
    cmp     r2, #0
    cmpne   r3, #0
    bxeq    lr
    push    {r4-r11, lr}
    sub     sp, sp, #40
    str     r0, [sp, #ROW]
    str     r1, [sp, #STRIDE]
    str     r2, [sp, #ROWS]
    str     r3, [sp, #PAIRS]
    ldr     r2, [sp, #ARGS]             @ add
    ldr     r12, [sp, #ARGS + 4]        @ w
    str     r12, [sp, #TW]
    movw    r10, #0x3bb5
    movt    r10, #0x1f12
    str     r10, [sp, #C1]
    lsl     r10, r10, #1
    str     r10, [sp, #C2]
.Lrow:
    ldr     r12, [sp, #TW]
    ldr     r3, [r12]                   @ h0
    ldr     r4, [r12, #V1]
    ldr     r10, [r12, #CARRY]
    asr     r4, r4, r10                 @ h1
    ldr     r5, [r12, #V2]
    ldr     r10, [r12, #CARRY + 4]
    asr     r5, r5, r10                 @ h2
    ldr     r6, [r12, #V3]
    ldr     r10, [r12, #CARRY + 8]
    asr     r6, r6, r10                 @ h3
    stepv   0
    stepv   V1
    stepv   V2
    stepv   V3
    ldr     r7, [r12, #WB]              @ b
    ldr     r9, [r12, #WDB]
    add     r9, r7, r9
    str     r9, [r12, #WB]
    ldr     r8, [r12, #WC]              @ c
    ldr     r9, [r12, #WDC]
    add     r9, r8, r9
    str     r9, [r12, #WC]
    ldr     r10, [r12, #WSB]
    str     r10, [sp, #SB]
    ldr     r9, [r12, #WDSB]
    add     r9, r10, r9
    str     r9, [r12, #WSB]
    ldr     r10, [r12, #WSR]
    str     r10, [sp, #SR]
    ldr     r9, [r12, #WDSR]
    add     r9, r10, r9
    str     r9, [r12, #WSR]
    ldr     r10, [r12, #WYH]
    str     r10, [sp, #YH]
    movw    r11, #0x6495
    movt    r11, #0x5f35
    add     r10, r10, r11
    str     r10, [r12, #WYH]
    ldr     r9, [r12, #WXH]             @ xh
    ldr     r11, [r12, #WSKIP]
    cmp     r11, #0
    beq     .Lpairs
.Lskip:
    add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    ldr     r10, [sp, #SB]
    add     r7, r7, r10
    ldr     r10, [sp, #SR]
    add     r8, r8, r10
    subs    r11, r11, #1
    bne     .Lskip
.Lpairs:
    ldr     r0, [sp, #ROW]
    ldr     r1, [sp, #PAIRS]
    add     r1, r0, r1, lsl #2          @ end
.Lpair:
    ldr     lr, [r0]                    @ pixel
    ldr     r10, [sp, #YH]
    eor     r12, r9, r10
    eor     r12, r12, r12, lsr #16
    uxth    r12, r12
    add     r12, r12, r3, asr #7
    usat    r12, #8, r12, asr #16       @ code 0
    add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    ldr     r11, [sp, #C1]
    add     r11, r9, r11
    eor     r11, r11, r10
    eor     r11, r11, r11, lsr #16
    uxth    r11, r11
    add     r11, r11, r3, asr #7
    usat    r11, #8, r11, asr #16       @ code 1
    add     r3, r3, r4
    add     r4, r4, r5
    add     r5, r5, r6
    orr     r12, r12, lr, lsl #8
    uxth    r12, r12
    ldrb    r12, [r2, r12]              @ d0 = add[Y0][code 0]
    and     r10, lr, #0xff00
    orr     r11, r11, r10
    ldrb    r11, [r2, r11]              @ d1
    adds    r10, r12, r11               @ sum
    beq     .Lnext
    uxtab   r12, r12, lr                @ Y0 + d0
    uxtab   r11, r11, lr, ror #8        @ Y1 + d1
    orr     r12, r12, r11, lsl #8
    add     r11, r7, #32768
    asr     r11, r11, #16
    mul     r11, r10, r11
    add     r11, r11, #256
    asr     r11, r11, #9
    uxtab   r11, r11, lr, ror #16       @ + Cb
    usat    r11, #8, r11
    orr     r12, r12, r11, lsl #16
    add     r11, r8, #32768
    asr     r11, r11, #16
    mul     r11, r10, r11
    add     r11, r11, #256
    asr     r11, r11, #9
    add     r11, r11, lr, lsr #24       @ + Cr
    usat    r11, #8, r11
    orr     r12, r12, r11, lsl #24
    str     r12, [r0]
.Lnext:
    ldr     r10, [sp, #SB]
    add     r7, r7, r10
    ldr     r10, [sp, #SR]
    add     r8, r8, r10
    ldr     r10, [sp, #C2]
    add     r9, r9, r10
    add     r0, r0, #4
    cmp     r0, r1
    bne     .Lpair
    ldr     r0, [sp, #ROW]
    ldr     r10, [sp, #STRIDE]
    add     r0, r0, r10
    str     r0, [sp, #ROW]
    ldr     r10, [sp, #ROWS]
    subs    r10, r10, #1
    str     r10, [sp, #ROWS]
    bne     .Lrow
    add     sp, sp, #40
    pop     {r4-r11, pc}
    .size   x70_halo_tile, .-x70_halo_tile

#if FM_HALATION_HALF
/*   void x70_halo_band_half(const struct half_band *band)
 *
 * FM_HALATION_HALF, config.half 1 (the X30's FAST look, pre-merge 38f13f1424 byte for byte; halation.c's
 * C model and struct half_band): the band's rows of each of its tiles, one light value per 2 x 2 block.
 * Per row the tile's terms give h256 = a1 + b1 wy, dh = a2 + b2 wy, b256, db, r256, dr likewise. On each
 * even row a fill (HFILL) takes h of each pair's even pixel, (h256 + dh w0 + ((n ^ n >> 16) & 0xffff)) >> 16
 * with n = (x NOISE_X) ^ (y NOISE_Y), and keeps add + h per pair on the stack (pairs <= 32); then that row
 * and the odd row below composite every pixel through those words (HCOMPOSITE): d = (add + h)[Y << 8], and
 * when the pair's d0 + d1 is not zero, with its even pixel's weight w0, Cb += (sum ((b256 + db w0) >> 16)
 * + 256) >> 9, saturated (Cr the same with r256, dr), each Y + d. An odd first row (band->odd, a band split)
 * first fills from the row above it (wy[-1], ny - NOISE_Y) without touching that row. r0 walks the rows;
 * the chroma terms stay in r3 r5 r6 r7 through a row's pixels. */
    .global x70_halo_band_half
    .type   x70_halo_band_half, %function
    .align  2
    .equ    NOISE_X2, 1042577258         @ 2 * 0x1f123bb5 (mod 2^32)
    .equ    NOISE_Y, 1597334677          @ 0x5f356495
    .equ    NOISE_Y2, 3194669354         @ 2 * 0x5f356495: fills are two rows apart
    @ struct half_band
    .equ    BFIRST, 0
    .equ    BWEIGHTS, 4
    .equ    BWY, 8
    .equ    BADD, 12
    .equ    BTILES, 16
    .equ    BCOLUMNS, 20
    .equ    BCOUNT, 24
    .equ    BROWS, 28
    .equ    BSTRIDE, 32
    .equ    BNY, 36
    .equ    BODD, 40
    @ a kept tile (struct half_kept, X70_HALO_WALK_BYTES apart): xoff pairs wx, then its terms; nx
    .equ    KTERMS, 12
    .equ    KNX, 60
    @ frame
    .equ    HROWS, 0                     @ rows left
    .equ    HWYP, 4                      @ the next row's weight
    .equ    HNY, 8                       @ the next fill row's y * NOISE_Y
    .equ    HSKIP, 12                    @ stride - pairs * 4: a row's end to the next row's start
    .equ    HPAIR_BYTES, 16
    .equ    HWX, 20
    .equ    HWXB, 24                     @ wx - 2 (sp + HBUF) - 8: w0 at HWXB + 2 * (the pair's word + 4)
    .equ    HADD, 28
    .equ    HTILE, 32                    @ the tile's terms
    .equ    HNX, 36                      @ the first pixel's x * NOISE_X
    .equ    HBUFEND, 40
    .equ    HBAND, 44
    .equ    HCOUNT, 48                   @ tiles left
    .equ    HCOL, 52                     @ the next tile's column
    .equ    HBUF, 56                     @ 32 words: add + h of each pair
    .equ    HFRAME, HBUF + 128

    @ add + h of each pair's even pixel at row weight lr (kept), its y * NOISE_Y at HNY (then + 2 rows').
    .macro  HFILL
    ldr     r12, [sp, #HTILE]
    ldm     r12, {r4-r7}                 @ a1 b1 a2 b2
    mla     r4, r5, lr, r4               @ h256
    mla     r5, r7, lr, r6               @ dh
    ldr     r7, [sp, #HNY]               @ y * NOISE_Y
    ldr     r12, =NOISE_Y2
    add     r12, r7, r12
    str     r12, [sp, #HNY]
    ldr     r2, [sp, #HWX]
    ldr     r6, [sp, #HNX]               @ x * NOISE_X
    ldr     r3, [sp, #HADD]
    add     r8, sp, #HBUF
    ldr     r9, [sp, #HBUFEND]
    ldr     r1, =NOISE_X2
1:  ldr     r10, [r2], #8                @ w0
    eor     r11, r6, r7
    eor     r11, r11, r11, lsr #16
    mla     r10, r5, r10, r4
    uxtah   r10, r10, r11                @ h << 16 | fraction
    add     r10, r3, r10, lsr #16        @ add + h
    str     r10, [r8], #4
    add     r6, r6, r1                   @ the next pair's x
    cmp     r8, r9
    bne     1b
    .endm

    @ The row at r0 at row weight lr through the kept add + h; then r0 on to the next row, done after the last.
    .macro  HCOMPOSITE
    ldr     r12, [sp, #HTILE]
    add     r12, r12, #16
    ldm     r12, {r3, r5-r11}            @ a3 b3 a4 b4 a5 b5 a6 b6
    mla     r3, r5, lr, r3               @ b256
    mla     r5, r7, lr, r6               @ db
    mla     r6, r9, lr, r8               @ r256
    mla     r7, r11, lr, r10             @ dr
    ldr     r1, [sp, #HPAIR_BYTES]
    add     r1, r0, r1                   @ end
    add     r2, sp, #HBUF
    ldr     r4, [sp, #HWXB]
    mov     r9, #256
    b       1f
    @ Written pair (r10 pixel, lr d0 | d1 << 8, r11 d0, r12 d1, r9 256; r8 scratch): Y0 + d0, Y1 + d1; Cb and
    @ Cr moved by the row's chroma terms at its w0 (kb = (b256 + db w0) >> 16 is the top halfword: smlatb),
    @ saturated; stored back.
3:  add     r10, r10, lr                 @ Y0 + d0, Y1 + d1
    ldr     r8, [r4, r2, lsl #1]         @ w0
    add     r11, r11, r12                @ sum
    mla     r12, r5, r8, r3              @ b256 + db w0
    smlatb  r12, r12, r11, r9            @ sum kb + 256
    ubfx    lr, r10, #16, #8
    add     lr, lr, r12, asr #9
    usat    lr, #8, lr
    bfi     r10, lr, #16, #8
    mla     r12, r7, r8, r6              @ r256 + dr w0
    smlatb  r12, r12, r11, r9            @ sum kr + 256
    lsr     lr, r10, #24
    add     lr, lr, r12, asr #9
    usat    lr, #8, lr
    bfi     r10, lr, #24, #8
    str     r10, [r0, #-4]
    cmp     r0, r1
    beq     2f
1:  ldr     lr, [r2], #4                 @ add + h
    ldr     r10, [r0], #4                @ pixel
    uxtb    r11, r10
    ldrb    r11, [lr, r11, lsl #8]       @ d0
    ubfx    r12, r10, #8, #8
    ldrb    r12, [lr, r12, lsl #8]       @ d1
    orrs    lr, r11, r12, lsl #8
    bne     3b
    cmp     r0, r1
    bne     1b
2:  ldr     r12, [sp, #HSKIP]
    add     r0, r0, r12
    ldr     r12, [sp, #HROWS]
    subs    r12, r12, #1
    str     r12, [sp, #HROWS]
    beq     .Lhdone
    .endm

x70_halo_band_half:
    push    {r4-r11, lr}
    sub     sp, sp, #HFRAME
    str     r0, [sp, #HBAND]
    ldr     r1, [r0, #BCOUNT]
    str     r1, [sp, #HCOUNT]
    ldr     r1, [r0, #BCOLUMNS]
    str     r1, [sp, #HCOL]
    ldr     r1, [r0, #BADD]
    str     r1, [sp, #HADD]
.Lhtile:
    ldr     r0, [sp, #HBAND]
    ldr     r12, [sp, #HCOL]
    ldrh    r1, [r12], #2
    str     r12, [sp, #HCOL]
    ldr     r7, [r0, #BTILES]
    add     r7, r7, r1, lsl #8           @ the tile (X70_HALO_WALK_BYTES 256 apart)
    ldm     r7, {r1-r3}                  @ xoff pairs wx
    add     r12, r7, #KTERMS
    str     r12, [sp, #HTILE]
    ldr     r12, [r7, #KNX]
    str     r12, [sp, #HNX]
    lsl     r2, r2, #2
    str     r2, [sp, #HPAIR_BYTES]
    add     r12, sp, #HBUF
    add     r4, r12, r2
    str     r4, [sp, #HBUFEND]
    ldr     r4, [r0, #BSTRIDE]
    sub     r4, r4, r2
    str     r4, [sp, #HSKIP]
    ldr     r4, [r0, #BWEIGHTS]
    add     r4, r4, r3, lsl #2
    str     r4, [sp, #HWX]
    sub     r4, r4, r12, lsl #1
    sub     r4, r4, #8
    str     r4, [sp, #HWXB]
    ldr     r4, [r0, #BROWS]
    str     r4, [sp, #HROWS]
    ldr     r5, [r0, #BWY]
    str     r5, [sp, #HWYP]
    ldr     r9, [r0, #BNY]
    ldr     r10, [r0, #BODD]
    ldr     r12, [r0, #BFIRST]
    add     r0, r12, r1                  @ the tile's first word
    cmp     r10, #0
    beq     .Lheven_first
    ldr     lr, [r5, #-4]                @ the row above's weight
    ldr     r12, =NOISE_Y
    sub     r9, r9, r12
    str     r9, [sp, #HNY]
    HFILL                                @ the row above, unwritten
    b       .Lhodd
.Lheven_first:
    str     r9, [sp, #HNY]
.Lheven:
    ldr     r12, [sp, #HWYP]
    ldr     lr, [r12], #4                @ wy
    str     r12, [sp, #HWYP]
    HFILL
    HCOMPOSITE
.Lhodd:
    ldr     r12, [sp, #HWYP]
    ldr     lr, [r12], #4                @ wy
    str     r12, [sp, #HWYP]
    HCOMPOSITE
    b       .Lheven
.Lhdone:
    ldr     r12, [sp, #HCOUNT]
    subs    r12, r12, #1
    str     r12, [sp, #HCOUNT]
    bne     .Lhtile
    add     sp, sp, #HFRAME
    pop     {r4-r11, pc}
    .ltorg
    .size   x70_halo_band_half, .-x70_halo_band_half
#endif
