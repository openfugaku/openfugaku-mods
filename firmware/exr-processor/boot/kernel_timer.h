/* Kernel timer channel 0 as stock stage 1 sets it up at 0x2714: counting up
 * from 0 without a reload, at 12 MHz / 64. For boot code that runs before the
 * stock kernel. */
#ifndef FM_KERNEL_TIMER_H
#define FM_KERNEL_TIMER_H

#include <stdint.h>

#define FM_KERNEL_TIMER_CONTROL 0x63u
#define FM_KERNEL_TIMER_COUNTS_PER_16_US 3u
#define FM_KERNEL_TIMER_REG(base, offset) (*(volatile uint32_t *)((base) + (offset)))

static inline void FM_KernelTimer_start(uint32_t base)
{
    FM_KERNEL_TIMER_REG(base, 0x0) = 0;
    FM_KERNEL_TIMER_REG(base, 0x4) = 0xffffffffu;
    FM_KERNEL_TIMER_REG(base, 0x8) = FM_KERNEL_TIMER_CONTROL;
}

static inline void FM_KernelTimer_delayMicroseconds(uint32_t base, uint32_t microseconds)
{
    uint32_t start = FM_KERNEL_TIMER_REG(base, 0x0);
    uint32_t counts = microseconds * FM_KERNEL_TIMER_COUNTS_PER_16_US / 16u + 1u;
    while (FM_KERNEL_TIMER_REG(base, 0x0) - start < counts)
        ;
}

#endif
