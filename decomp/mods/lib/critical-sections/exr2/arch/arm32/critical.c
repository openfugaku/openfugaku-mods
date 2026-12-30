#include "../../../include/target/fm_critical_provider.h"

FM_CriticalToken FM_CriticalProvider_mask(void)
{
    unsigned int state;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(state) :: "memory");
    return state;
}

void FM_CriticalProvider_restore(FM_CriticalToken state)
{
    __asm__ volatile("msr cpsr_c, %0" :: "r"(state) : "memory");
}

unsigned int FM_CriticalProvider_coreCount(void) { return 2; }

#ifdef X70MOD_DEBUG
/* The offset of this core's own debug registers (DBGDSAR, valid when its low
 * bits are set) tells the cores apart, as lib/tasks/exr2 does on EXR II.
 * Otherwise an ARMv7 multiprocessor MPIDR (bit 31 set) names the core. */
unsigned int FM_CriticalProvider_core(void)
{
    unsigned int value;
    __asm__ volatile("mrc p14, 0, %0, c2, c0, 0" : "=r"(value));
    if ((value & 3u) == 3u) return value;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(value));
    return value & 0x80000000u ? (value & 0xffu) + 1u : 1u;
}

/* Read from RAM after the core stops on the undefined instruction below. */
volatile struct {
    unsigned int kind;
    unsigned int word;
    unsigned int owner;
    unsigned int caller;
    unsigned int core;
} FM_CriticalProvider_lastFault;

void FM_CriticalProvider_fault(enum FM_CriticalFaultKind kind, volatile unsigned int *word,
                               unsigned int owner, const void *caller)
{
    FM_CriticalProvider_lastFault.kind = (unsigned int)kind;
    FM_CriticalProvider_lastFault.word = (unsigned int)word;
    FM_CriticalProvider_lastFault.owner = owner;
    FM_CriticalProvider_lastFault.caller = (unsigned int)caller;
    FM_CriticalProvider_lastFault.core = FM_CriticalProvider_core();
    __asm__ volatile("dsb\n\t.inst 0xe7f000f0" ::: "memory");
    for (;;) {}
}
#endif
