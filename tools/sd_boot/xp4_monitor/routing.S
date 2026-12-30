/* Routing Trampoline for Fujifilm X-T3 (xt3-511, quad Cortex-A7) SD-boot bring-up.
 *
 * Placed at DRAM 0x0003ff10 (or alternative proposed address in free space).
 * Replaces the old parking trampoline at 0x3ff10..0x3ff30.
 *
 * Core routing via MPIDR & 3:
 *   - Core 0: sets bit 1 in mask at buffer+8 (0x3f008), flushes line via DCCMVAC + DSB SY
 *     using ONLY dead registers (r2, ip) and no stack, then enters kernel via
 *     `mov pc, r3` (r3 holds 0x578a8).
 *   - Core 1: branches to monitor_entry (0x0003e000).
 *   - Cores 2-3: park in an infinite loop (`b .`).
 *
 * Register liveness at 0x180:
 *   - r0: LIVE (holds section table record 5 / boot params, kernel saves to r7)
 *   - r1: LIVE (holds table pointer 0xf6e0, kernel saves to r8)
 *   - r3: LIVE (holds kernel entry address 0x578a8, used by mov pc, r3)
 *   - r2: DEAD (overwritten by kernel stack setup before any read)
 *   - ip: DEAD (scratch register r12, not read by kernel)
 *   - sp: unmapped/unknown stack; no push/pop allowed
 *   - flags: DEAD (clobbered by kernel mode switches)
 */
.syntax unified
.arm
.cpu cortex-a7

.ifndef BUF
.equ BUF, 0x0003f000
.endif

.global routing_entry
routing_entry:
    mrc   p15, 0, r2, c0, c0, 5    /* MPIDR */
    and   r2, r2, #3               /* r2 = core index (0, 1, 2, 3) */
    subs  r2, r2, #1               /* Core 0: -1, Core 1: 0, Cores 2, 3: > 0 */
    beq   monitor_entry            /* Core 1 -> 0x3e000 */
    bgt   .Lpark                   /* Cores 2, 3 -> park */

    /* Core 0 path: sets bit 1 (ID 1) in the mask at BUF + 8 */
    mov   r2, #BUF                 /* r2 = 0x3f000 (valid rotated immediate) */
    ldr   ip, [r2, #8]             /* read mask */
    orr   ip, ip, #2               /* bit 1 (1 << 1) */
    str   ip, [r2, #8]             /* write mask */
    mcr   p15, 0, r2, c7, c10, 1   /* DCCMVAC buf line -> PoC (DRAM) */
    dsb   sy                       /* DSB */
    mov   pc, r3                   /* Core 0 enters kernel at 0x578a8 */

.Lpark:
    b     .Lpark                   /* Cores 2, 3 park forever */
