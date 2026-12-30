/* Routing Trampoline (core-test variant) for Fujifilm X-T3 (xt3-511, quad Cortex-A7)
 * SD-boot bring-up.
 *
 * Placed at DRAM 0x0003ff10.
 *
 * Diagnostic goal:
 * Verify whether Cores 1-3 reach 0x180 at all in SD boot.
 * Each secondary core, as soon as it reaches 0x180, paints the LED a distinct color
 * at a distinct time, with NO cache or SCTLR operations, no stack, and no memory
 * access except the LED register at 0xfff41380.
 *
 * Register liveness at 0x180:
 *   - r0: LIVE (holds section table record 5 / boot params, kernel saves to r7)
 *   - r1: LIVE (holds table pointer 0xf6e0, kernel saves to r8)
 *   - r3: LIVE (holds kernel entry address 0x578a8, used by mov pc, r3)
 *   - r2: DEAD (overwritten by kernel stack setup before any read; scratch)
 *   - ip: DEAD (scratch register r12, not read by kernel; scratch)
 *   - sp: unmapped/unknown stack; no push/pop allowed
 *   - flags: DEAD (clobbered by kernel mode switches)
 *
 * Routing by core ID = MPIDR & 3:
 *   - Core 0: IDENTICAL behavior to routing.S Core 0 path: sets bit 1 in mask
 *     at BUF + 8 (0x3f008), flushes line via DCCMVAC + DSB SY,
 *     then enters kernel via `mov pc, r3`. Does NOT touch the LED.
 *   - Core 1: writes LED register 0xfff41380 with 0x000c0004 (RED) immediately,
 *     then parks (`b .`).
 *   - Core 2: busy-waits DELAY = 0x1000000 iterations (subs/bne loop), then writes
 *     0x000c000c (AMBER), then parks (`b .`).
 *   - Core 3: busy-waits 2*DELAY = 0x2000000 iterations (subs/bne loop), then writes
 *     0x000c0000 (LED OFF), then parks (`b .`).
 *
 * Timing rationale (estimate):
 * I-cache and D-cache are off on all cores at this point, so each loop iteration is
 * a couple of uncached DRAM fetches (roughly 0.1-0.2 us per iteration). Therefore
 * DELAY = 0x1000000 (~16.7M iterations) is estimated at roughly 1.5-3 s.
 * Core 1 (RED) fires immediately. Core 2 (AMBER) fires about DELAY later (~1.5-3 s).
 * Core 3 (LED OFF) fires about 2*DELAY later (~3-6 s).
 * Note that this timing is an estimate and depends on DRAM latency under contention.
 */
.syntax unified
.arm
.cpu cortex-a7

.ifndef BUF
.equ BUF, 0x0003f000
.endif

.equ LED, 0xfff41380
.equ DELAY, 0x01000000

.global routing_entry
routing_entry:
    mrc   p15, 0, r2, c0, c0, 5    /* MPIDR */
    and   r2, r2, #3               /* r2 = core index (0, 1, 2, 3) */
    subs  r2, r2, #1               /* Core 0: -1, Core 1: 0, Cores 2, 3: > 0 */
    beq   .Lcore1                  /* Core 1 -> RED */
    bgt   .Lcore2_or_3             /* Cores 2, 3 -> wait loops */

    /* Core 0 path: identical to routing.S (sets bit 1 in mask at BUF+8) */
    mov   r2, #BUF                 /* r2 = 0x3f000 */
    ldr   ip, [r2, #8]             /* read mask */
    orr   ip, ip, #2               /* bit 1 (1 << 1) */
    str   ip, [r2, #8]             /* write mask */
    mcr   p15, 0, r2, c7, c10, 1   /* DCCMVAC buf line -> PoC (DRAM) */
    dsb   sy                       /* DSB */
    mov   pc, r3                   /* Core 0 enters kernel at 0x578a8 */

.Lcore2_or_3:
    subs  r2, r2, #1               /* Core 2: 0, Core 3: 1 */
    bne   .Lcore3                  /* Core 3 -> 2*DELAY loop */

    /* Core 2: busy-wait DELAY, write AMBER (0x000c000c), park */
.Lcore2:
    mov   r2, #DELAY
.Ldelay2:
    subs  r2, r2, #1
    bne   .Ldelay2
    movw  r2, #:lower16:LED
    movt  r2, #:upper16:LED
    movw  ip, #:lower16:0x000c000c
    movt  ip, #:upper16:0x000c000c
    str   ip, [r2]
.Lpark2:
    b     .Lpark2

    /* Core 1: write RED (0x000c0004) immediately, park */
.Lcore1:
    movw  r2, #:lower16:LED
    movt  r2, #:upper16:LED
    movw  ip, #:lower16:0x000c0004
    movt  ip, #:upper16:0x000c0004
    str   ip, [r2]
.Lpark1:
    b     .Lpark1

    /* Core 3: busy-wait 2*DELAY, write OFF (0x000c0000), park */
.Lcore3:
    mov   r2, #(2 * DELAY)
.Ldelay3:
    subs  r2, r2, #1
    bne   .Ldelay3
    movw  r2, #:lower16:LED
    movt  r2, #:upper16:LED
    movw  ip, #:lower16:0x000c0000
    movt  ip, #:upper16:0x000c0000
    str   ip, [r2]
.Lpark3:
    b     .Lpark3
