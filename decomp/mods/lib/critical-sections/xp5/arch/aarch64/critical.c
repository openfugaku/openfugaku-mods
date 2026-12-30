#include "../../../include/target/fm_critical_provider.h"

FM_CriticalToken FM_CriticalProvider_mask(void)
{
    unsigned long state;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(state) :: "memory");
    return (FM_CriticalToken)state;
}

void FM_CriticalProvider_restore(FM_CriticalToken token)
{
    __asm__ volatile("msr daif, %0" :: "r"((unsigned long)token) : "memory");
}

unsigned int FM_CriticalProvider_coreCount(void) { return 4; }

#ifdef X70MOD_DEBUG
unsigned int FM_CriticalProvider_core(void)
{
    unsigned long mpidr;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(mpidr));
    return (unsigned int)(mpidr & 0xffu) + 1u;
}

/* Read from RAM after the core stops on the trap below. */
volatile struct {
    unsigned int kind;
    unsigned long word;
    unsigned int owner;
    unsigned long caller;
    unsigned int core;
} FM_CriticalProvider_lastFault;

void FM_CriticalProvider_fault(enum FM_CriticalFaultKind kind, volatile unsigned int *word,
                               unsigned int owner, const void *caller)
{
    FM_CriticalProvider_lastFault.kind = (unsigned int)kind;
    FM_CriticalProvider_lastFault.word = (unsigned long)word;
    FM_CriticalProvider_lastFault.owner = owner;
    FM_CriticalProvider_lastFault.caller = (unsigned long)caller;
    FM_CriticalProvider_lastFault.core = FM_CriticalProvider_core();
    __asm__ volatile("dsb sy" ::: "memory");
    __builtin_trap();
}
#endif
