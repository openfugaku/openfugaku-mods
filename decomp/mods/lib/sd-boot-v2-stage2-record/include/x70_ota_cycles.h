/* Cycle accumulator in the reserved stage-2 handoff area. */
#ifndef X70_OTA_CYCLES_H
#define X70_OTA_CYCLES_H

#include "fm_stage2_layout.h"   /* FM_BOOT_CYCLES_BASE */

#ifndef __ASSEMBLER__
/* Called while our PMCCNTR is enabled. Snapshot and restart it so that the
 * handoff always contains the sum of completed intervals. */
static inline unsigned long long fm_boot_cycles_snapshot(void)
{
    volatile unsigned long long *total =
        (volatile unsigned long long *)FM_BOOT_CYCLES_BASE;
    unsigned int cycles, control;
    __asm__ volatile ("mrc p15, 0, %0, c9, c13, 0" : "=r" (cycles));
    *total += cycles;
    __asm__ volatile ("mrc p15, 0, %0, c9, c12, 0" : "=r" (control));
    control |= 5u;
    __asm__ volatile ("mcr p15, 0, %0, c9, c12, 0\n\tisb" :: "r" (control) : "memory");
    return *total;
}

static inline void fm_boot_cycles_restart(void)
{
    unsigned int control = 5u, enable = 0x80000000u;
    __asm__ volatile ("mcr p15, 0, %0, c9, c12, 0\n\t"
                      "mcr p15, 0, %1, c9, c12, 1\n\tisb"
                      :: "r" (control), "r" (enable) : "memory");
}
#endif
#endif
