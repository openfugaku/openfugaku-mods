/* Routing Trampoline (monitor-3core variant) for Fujifilm X-T3 (xt3-511, quad Cortex-A7)
 * SD-boot bring-up.
 *
 * Placed at DRAM 0x0003ff10.
 *
 * Core routing via MPIDR & 3:
 *   - Core 3: branches to monitor_entry (0x0003e000).
 *   - Cores 1, 2: enter kernel directly via `mov pc, r3` (untouched r0, r1, r3).
 *   - Core 0: sets bit 1 in mask at buffer+8 (0x3f008), flushes line via DCCMVAC + DSB SY
 *     using ONLY dead registers (r2, ip) and no stack, then enters kernel via
 *     `mov pc, r3`.
 *
 * Register liveness at 0x180:
 *   - r0: LIVE (holds section table record 5 / boot params, kernel saves to r7)
 *   - r1: LIVE (holds table pointer 0xf6e0, kernel saves to r8)
 *   - r3: LIVE (holds kernel entry address 0x578a8, used by mov pc, r3)
 *   - r2: DEAD (overwritten by kernel stack setup before any read; scratch)
 *   - ip: DEAD (scratch register r12, not read by kernel; scratch)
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
    mrc   p15, 0, r2, c0, c0, 5    /* 0x3ff10 ee102fb0: MPIDR */
    and   r2, r2, #3               /* 0x3ff14 e2022003: r2 = core index */
    cmp   r2, #3                   /* 0x3ff18 e3520003 */
    beq   monitor_entry            /* 0x3ff1c 0afff837: Core 3 -> monitor entry (0x3e000) */
    cmp   r2, #0                   /* 0x3ff20 e3520000 */
    movne pc, r3                   /* 0x3ff24 11a0f003: Cores 1, 2 -> stock kernel entry */
    mov   r2, #BUF                 /* 0x3ff28 e3a02a3f: r2 = 0x3f000 */
    ldr   ip, [r2, #8]             /* 0x3ff2c e592c008: read mask group 0 */
    orr   ip, ip, #2               /* 0x3ff30 e38cc002: set bit 1 */
    str   ip, [r2, #8]             /* 0x3ff34 e582c008: write mask group 0 */
    mcr   p15, 0, r2, c7, c10, 1   /* 0x3ff38 ee072f3a: DCCMVAC buf line -> PoC (DRAM) */
    dsb   sy                       /* 0x3ff3c f57ff04f: DSB */
    mov   pc, r3                   /* 0x3ff40 e1a0f003: Core 0 -> kernel entry */
