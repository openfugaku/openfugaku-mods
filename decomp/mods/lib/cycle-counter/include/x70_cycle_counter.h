#ifndef X70_CYCLE_COUNTER_H
#define X70_CYCLE_COUNTER_H

/* Borrow the cycle counter while preserving the PMU state. begin returns 0
 * when the counter is available and a negative value otherwise. */
int x70_cycles_begin(void);
unsigned int x70_cycles_sample(void);
unsigned int x70_cycles_finish(void);
int x70_cycles_verify(void);
/* Returns 1 for the undivided counter, 64 for the divided counter, or 0 when
 * the current borrow is unavailable. */
unsigned int x70_cycles_divisor(void);

/* Read the local PMU counter. A caller measuring a phase must stay on the
 * same core and account for wrap with unsigned subtraction. */
static inline unsigned int x70_cycles_read_local(void)
{
    unsigned int cycles;
    __asm__ volatile("mrc p15,0,%0,c9,c13,0" : "=r"(cycles) :: "memory");
    return cycles;
}

/* Leave the local cycle counter enabled at full resolution. The caller owns
 * that core's cycle counter and keeps this out of interrupt context. */
static inline int x70_cycles_enable_local(unsigned int *control, unsigned int *enabled)
{
    unsigned int interrupts;
    __asm__ volatile("mrc p15,0,%0,c9,c12,0" : "=r"(*control));
    __asm__ volatile("mrc p15,0,%0,c9,c12,1" : "=r"(*enabled));
    __asm__ volatile("mrc p15,0,%0,c9,c14,1" : "=r"(interrupts));
    const unsigned int cycle = 1u << 31;
    if (interrupts & cycle) return -75;
    if (!(*control & 1u) && (*enabled & ~cycle)) return -74;

    /* PMCR's read-only identification fields must not be written. Keep
     * export and prohibited-region policy; do not reset event counters. */
    unsigned int full_rate = (*control & 0x30u) | 1u;
    __asm__ volatile("mcr p15,0,%0,c9,c12,0\n\t"
                     "mcr p15,0,%1,c9,c12,1\n\tisb"
                     :: "r"(full_rate), "r"(cycle) : "memory");
    return 0;
}

#endif
