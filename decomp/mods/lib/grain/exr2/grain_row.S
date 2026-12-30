#include "../store_seam.h"

/* The store's rows (../store.c), the EXR II bodies' whole grain: four Y0 Y1 Cb Cr groups per step (ARMv7-R, ARM
 * state). table starts with a halfword per luma level (Y0 >> 4) at level * 16, its slot's offset; a slot holds
 * 256 pairs x {positive deltas, negative deltas}: two words whose bytes 0 and 1 apply to Y0 and Y1 and whose
 * bytes 2 and 3 are zero. uqadd8/uqsub8 add and subtract them with exact 0..255 clipping, so chroma does not
 * change. *_nopld: no preload of the plane. */
    .syntax unified
    .arm
    .text

    .macro grain_apply data
    uqadd8  \data, \data, r10
    uqsub8  \data, \data, r11
    .endm

    /* store.c's rows: four groups, each noise a byte, b0 << 4 | b1 of the store's 16 x 16 pairs; the entry is
     * at (slot << 8 | byte) << 3, slots 2 KiB apart. */
    .macro store_four
    ldm     r0, {r4-r7}
    and     r8, r4, #0xf0
    and     r9, r5, #0xf0
    ldrb    r12, [r2], #1
    ldrh    r8, [r3, r8]                    @ the level's slot offset
    ldrb    lr, [r2], #1
    ldrh    r9, [r3, r9]
    and     r10, r6, #0xf0
    add     r8, r8, r12, lsl #3             @ the group's table offset
    and     r11, r7, #0xf0
    add     r9, r9, lr, lsl #3
    ldrh    r12, [r3, r10]
    ldrh    lr, [r3, r11]
    ldrd    r10, r11, [r3, r8]
    ldrb    r8, [r2], #1
    grain_apply r4
    ldrd    r10, r11, [r3, r9]
    ldrb    r9, [r2], #1
    add     r8, r12, r8, lsl #3
    grain_apply r5
    add     r9, lr, r9, lsl #3
    ldrd    r10, r11, [r3, r8]
    add     r0, r0, #16                     @ ahead of the store, which needs no write-back
    grain_apply r6
    ldrd    r10, r11, [r3, r9]
    grain_apply r7
    stmdb   r0, {r4-r7}
    .endm

    /* void x70_grain_row_store(unsigned int *line, unsigned int groups, const unsigned char *noise,
     *                          const unsigned int *table): groups a positive multiple of 4. */
    .macro store_row name, prefetch=1
    .global \name
    .type \name, %function
\name:
    push    {r4-r11, lr}
1:
    .if \prefetch
    pld     [r0, #128]                      @ the plane four lines ahead
    .endif
    store_four
    subs    r1, r1, #4
    bne     1b
    pop     {r4-r11, pc}
    .size \name, . - \name
    .endm

    /* void FM_grainRegionRows(unsigned int *line, const unsigned int *table, const struct grain_walk *walk,
     *                         const struct grain_region *region) (store.c): `rows` rows of one region. A row's head quad: two
     * groups cross-faded with the left neighbor's continuation through seam[0 .. 3][neighbor << 4 | own] (a byte
     * each), then two of the region's own; then `before` quads from the store and `after` more from 128 bytes back.
     * A stored row repeats its first word, so no quad read wraps. Each row preloads the next one: the plane a line
     * every two quads, and the store's lines spread over the row. Both
     * structures are copied to the stack, where the kernel advances the walk. */
    .equ GW_OWN, 0
    .equ GW_LEFT, 4
    .equ GW_ROWS, 8
    .equ GW_ADVANCE, 12
    .equ GW_NEXT, 16
    .equ GW_LAST_NEXT, 20
    .equ GW_SEAM, 24
    .equ GR_OWN_STEP, 28
    .equ GR_LEFT_STEP, 32
    .equ GR_AT, 36
    .equ GR_MIDDLE, 40
    .equ GR_END, 44
    .equ GR_QUADS, 48                       @ before | after << 8
    .equ GW_HEAD, 52                        @ the head quad's bins, then the noise pointer
    .equ GW_NOISE, 56
    .equ GW_PENDING, 60
    .equ GW_BYTES, 64

    /* Head group g of a region: the neighbor's continuation (r4) and the region's own (r7) bins cross-faded through
     * seam[2g] and seam[2g + 1] (r8), into the head quad on the stack. */
    .macro seam_group g
    ldrb    r9, [r4, #\g]
    ldrb    r10, [r7, #\g]
    and     r11, r9, #0xf0
    orr     r11, r11, r10, lsr #4
    .if \g
    add     r11, r11, #(512 * \g)
    .endif
    ldrb    r11, [r8, r11]
    and     r9, r9, #15
    and     r10, r10, #15
    orr     r10, r10, r9, lsl #4
    add     r10, r10, #(512 * \g + 256)
    ldrb    r10, [r8, r10]
    orr     r10, r10, r11, lsl #4
    strb    r10, [sp, #(GW_HEAD + \g)]
    .endm

    .macro region_rows name
    .global \name
    .type \name, %function
\name:
    push    {r4-r11, lr}
    sub     sp, sp, #GW_BYTES
    ldm     r2, {r4-r10}
    stm     sp, {r4-r10}
    ldm     r3, {r4-r9}
    add     r12, sp, #GR_OWN_STEP
    mov     r3, r1
    stm     r12, {r4-r9}
1:  ldrd    r4, r5, [sp, #GW_OWN]           @ own, left
    ldrd    r10, r11, [sp, #GR_OWN_STEP]    @ and their steps
    ldr     r8, [sp, #GW_SEAM]
    add     r10, r4, r10
    mov     r7, r4
    add     r11, r5, r11
    mov     r4, r5
    strd    r10, r11, [sp, #GW_OWN]
    pld     [r10]
    pld     [r11]
    seam_group 0
    seam_group 1
#if GRAIN_STORE_SEAM == 8
    seam_group 2
    seam_group 3
#else
    ldrb    r9, [r7, #2]                    @ the region's own
    ldrb    r10, [r7, #3]
    strb    r9, [sp, #(GW_HEAD + 2)]
    strb    r10, [sp, #(GW_HEAD + 3)]
#endif
    ldr     r9, [sp, #GR_AT]
    ldr     r8, [sp, #GW_NEXT]
    ldr     r1, [sp, #GR_QUADS]
    add     r9, r7, r9
    pld     [r0, r8]
    str     r9, [sp, #GW_NOISE]
    lsr     r10, r1, #8
    and     r1, r1, #15
    str     r10, [sp, #GW_PENDING]
    add     r2, sp, #GW_HEAD
    store_four                              @ the head; r2 now at the noise pointer
    ldr     r8, [sp, #GW_OWN]
    ldr     r9, [sp, #GR_MIDDLE]
    ldr     r2, [r2]
    pld     [r8, r9]
2:  tst     r1, #1                          @ r1 quads: one if odd, then pairs
    beq     3f
    ldr     r8, [sp, #GW_NEXT]
    sub     r1, r1, #1
    pld     [r0, r8]
    store_four
3:  cmp     r1, #0
    beq     5f
4:  ldr     r8, [sp, #GW_NEXT]
    pld     [r0, r8]
    store_four
    store_four
    subs    r1, r1, #2
    bne     4b
5:  ldr     r1, [sp, #GW_PENDING]
    cmp     r1, #0
    beq     6f
    mov     r8, #0
    sub     r2, r2, #128
    str     r8, [sp, #GW_PENDING]
    b       2b
6:  ldr     r1, [sp, #GW_ROWS]
    ldr     r8, [sp, #GW_ADVANCE]
    ldr     r9, [sp, #GW_OWN]
    ldr     r10, [sp, #GR_END]
    subs    r1, r1, #1
    addeq   sp, sp, #GW_BYTES
    popeq   {r4-r11, pc}
    pld     [r9, r10]
    add     r0, r0, r8
    str     r1, [sp, #GW_ROWS]
    cmp     r1, #1
    ldreq   r8, [sp, #GW_LAST_NEXT]
    streq   r8, [sp, #GW_NEXT]
    b       1b
    .size \name, . - \name
    .endm

    /* One group of a seam row: the bins above (r9) and the region's own (r2), cross-faded through seam[r] (r8), applied
     * to `data`. */
    .macro seam_one data
    ldrb    r12, [r9], #1
    ldrb    lr, [r2], #1
    and     r10, r12, #0xf0
    orr     r10, r10, lr, lsr #4
    ldrb    r10, [r8, r10]
    and     r12, r12, #15
    and     lr, lr, #15
    orr     lr, lr, r12, lsl #4
    ldrb    lr, [r8, lr]
    orr     r12, lr, r10, lsl #4
    and     lr, \data, #0xf0
    ldrh    lr, [r3, lr]
    add     lr, lr, r12, lsl #3
    ldrd    r10, r11, [r3, lr]
    grain_apply \data
    .endm

    /* void x70_grain_row_seam(unsigned int *line, unsigned int quads, const unsigned char *noise,
     *                         const unsigned int *table, const unsigned char *above, const unsigned char *fade)
     * (store.c): quads > 0 quads of a seam row, each group's bins those of noise and above cross-faded through
     * fade[above << 4 | noise] per pixel. */
    .macro seam_row name
    .global \name
    .type \name, %function
\name:
    push    {r4-r11, lr}
    ldr     r9, [sp, #36]
    ldr     r8, [sp, #40]
1:
    pld     [r0, #128]
    ldm     r0, {r4-r7}
    seam_one r4
    seam_one r5
    seam_one r6
    seam_one r7
    add     r0, r0, #16
    stmdb   r0, {r4-r7}
    subs    r1, r1, #1
    bne     1b
    pop     {r4-r11, pc}
    .size \name, . - \name
    .endm

    store_row x70_grain_row_store
    store_row x70_grain_row_store_nopld, 0
    region_rows FM_grainRegionRows
    seam_row x70_grain_row_seam

/* CCSIDR of the level-1 data cache, for the status stamp:
 *
 *   unsigned int x70_grain_dcache_geometry(void) */
    .global x70_grain_dcache_geometry
    .type x70_grain_dcache_geometry, %function
x70_grain_dcache_geometry:
    mov     r0, #0
    mcr     p15, 2, r0, c0, c0, 0
    isb
    mrc     p15, 1, r0, c0, c0, 0
    bx      lr
    .size x70_grain_dcache_geometry, . - x70_grain_dcache_geometry
