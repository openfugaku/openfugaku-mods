#include <stdint.h>

#include "../include/target/fm_tasks_provider.h"

/* X-Processor Pro and 4 (Cortex-A): MPIDR's affinity level 0 names the core. */
uint32_t FM_Tasks_providerCore(void)
{
    unsigned int mpidr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    return mpidr & 0xffu;
}
