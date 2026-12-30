/* Core 1 Monitor for Fujifilm X-T3 (xt3-511, quad Cortex-A7) SD-boot bring-up.
 *
 * Placed at DRAM 0x0003e000.
 * Runs on Core 1 in ARM mode with caches and MMU OFF (hardware-proven instructions only).
 * Reads the 32-bit checkpoint masks at 0x0003f008 + 4*g (buffer+8+4*g) for
 * g = 0 .. GROUPS-1 and continuously blinks human-readable checkpoint ID frames
 * on the status LED at 0xfff41380.
 *
 * Startup prelude (run once at monitor entry):
 *   RED (0x000c0004) for 2T, then OFF (0x000c0000) for 1T.
 *
 * Cycle format (repeated forever):
 *   1. SYNC: AMBER for 4T, then OFF for 2T.
 *   2. For g = 0 .. GROUPS - 1:
 *        if g > 0: AMBER 1T, OFF 2T (group separator)
 *        show group g: highest set bit of mask[g] as tens red, units green
 *                      (if mask[g] == 0, show nothing)
 *        OFF 2T
 *   3. TAIL: OFF 4T, then repeat indefinitely.
 *
 * Stack-free: Core 1 enters with unknown stack pointer, so no push/pop is used.
 * No CP15 or barrier instructions (no mrc, mcr, isb, dsb, dmb, wfe, wfi, svc).
 */
.syntax unified
.arm
.cpu cortex-a7

.equ LED,   0xfff41380
.ifndef BUF
.equ BUF,   0x0003f000
.endif
.ifndef CELL
.equ CELL,  0x00300000
.endif
.ifndef GROUPS
.equ GROUPS, 1
.endif

.global monitor_entry
monitor_entry:
    /* Base pointers kept in dedicated registers */
    movw  r4, #:lower16:LED
    movt  r4, #:upper16:LED
    movw  r5, #:lower16:BUF
    movt  r5, #:upper16:BUF

    /* Startup prelude: store RED (0x000c0004), hold 2T, store OFF (0x000c0000), hold 1T */
    movw  r3, #:lower16:0x000c0004
    movt  r3, #:upper16:0x000c0004
    str   r3, [r4]
    mov   r0, #2
    bl    delay_cells

    movw  r3, #:lower16:0x000c0000
    movt  r3, #:upper16:0x000c0000
    str   r3, [r4]
    mov   r0, #1
    bl    delay_cells

.Lcycle_loop:
    /* 1. SYNC: AMBER 4T, then OFF 2T */
    mov   r2, #0xc                 /* AMBER */
    bl    set_led
    mov   r0, #4
    bl    delay_cells

    mov   r2, #0                   /* OFF */
    bl    set_led
    mov   r0, #2
    bl    delay_cells

    /* 2. Group loop: g = 0 .. GROUPS - 1 */
    mov   r9, #0                   /* g = 0 */

.Lgroup_loop:
    /* if g > 0: group separator AMBER 1T, OFF 2T */
    cmp   r9, #0
    beq   .Lno_sep

    mov   r2, #0xc                 /* AMBER */
    bl    set_led
    mov   r0, #1
    bl    delay_cells

    mov   r2, #0                   /* OFF */
    bl    set_led
    mov   r0, #2
    bl    delay_cells

.Lno_sep:
    /* Load mask for group g from BUF + 8 + 4*g */
    add   r1, r5, #8
    ldr   r6, [r1, r9, lsl #2]     /* r6 = mask[g] */

    /* If mask[g] == 0: show nothing */
    cmp   r6, #0
    beq   .Lgroup_done

    /* Find highest set bit index (31 down to 0) */
    mov   r7, #31
.Lfind_bit:
    lsr   r8, r6, r7
    and   r8, r8, #1
    cmp   r8, #0
    bne   .Lbit_found
    subs  r7, r7, #1
    bpl   .Lfind_bit
    mov   r7, #0
.Lbit_found:
    mov   r6, r7                   /* r6 = highest bit index */
    bl    emit_number

.Lgroup_done:
    /* Gap after group display: OFF 2T */
    mov   r2, #0                   /* OFF */
    bl    set_led
    mov   r0, #2
    bl    delay_cells

    /* Advance to next group: g++ */
    add   r9, r9, #1
    cmp   r9, #GROUPS
    blo   .Lgroup_loop

    /* 3. Tail: OFF 4T */
    mov   r2, #0                   /* OFF */
    bl    set_led
    mov   r0, #4
    bl    delay_cells

    b     .Lcycle_loop

/* emit_number:
 *   Input: r6 = number to display (0..31)
 *   Uses r12 as return address holder (stack-free).
 *   Displays tens red blinks, extra OFF 2T if tens > 0, units green blinks.
 */
.global emit_number
emit_number:
    mov   r12, lr

    /* Repeated subtraction: tens = id / 10, units = id % 10 */
    mov   r7, #0                   /* tens = 0 */
    mov   r8, r6                   /* units = id */
.Ldiv_loop:
    cmp   r8, #10
    blo   .Ldiv_done
    sub   r8, r8, #10
    add   r7, r7, #1
    b     .Ldiv_loop
.Ldiv_done:

    /* TENS red blinks: tens times (RED 1T, OFF 1T) */
    cmp   r7, #0
    beq   .Lunits_start

.Ltens_loop:
    mov   r2, #4                   /* RED */
    bl    set_led
    mov   r0, #1
    bl    delay_cells

    mov   r2, #0                   /* OFF */
    bl    set_led
    mov   r0, #1
    bl    delay_cells

    subs  r7, r7, #1
    bne   .Ltens_loop

    /* Extra OFF 2T after tens group */
    mov   r2, #0                   /* OFF */
    bl    set_led
    mov   r0, #2
    bl    delay_cells

.Lunits_start:
    /* UNITS green blinks: units times (GREEN 1T, OFF 1T) */
    cmp   r8, #0
    beq   .Lemit_done

.Lunits_loop:
    mov   r2, #8                   /* GREEN */
    bl    set_led
    mov   r0, #1
    bl    delay_cells

    mov   r2, #0                   /* OFF */
    bl    set_led
    mov   r0, #1
    bl    delay_cells

    subs  r8, r8, #1
    bne   .Lunits_loop

.Lemit_done:
    bx    r12

/* set_led:
 *   Input: r2 = color code (0=OFF, 4=RED, 8=GREEN, 0xc=AMBER)
 *   Writes (0x000c0000 | r2) to [r4] (0xfff41380).
 */
.global set_led
set_led:
    mov   r3, #0x000c0000
    orr   r3, r3, r2
    str   r3, [r4]
    bx    lr

/* delay_cells:
 *   Input: r0 = number of cells (T)
 *   Spins r0 times on a loop of CELL iterations: subs r1, r1, #1; bne
 */
.global delay_cells
delay_cells:
    cmp   r0, #0
    bxeq  lr
.Lcell_loop:
    movw  r1, #:lower16:CELL
    movt  r1, #:upper16:CELL
.Lsub_loop:
    subs  r1, r1, #1
    bne   .Lsub_loop
    subs  r0, r0, #1
    bne   .Lcell_loop
    bx    lr
