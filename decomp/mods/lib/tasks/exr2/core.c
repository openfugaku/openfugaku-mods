#include <stdint.h>

#include "../include/target/fm_tasks_provider.h"

/* MPIDR does not tell EXR II's Cortex-R4F cores apart; the offset of each
 * core's own debug registers does (fm_tasks.h). Tested on both emulated
 * cores in tests/test_core.py. */
uint32_t FM_Tasks_providerCore(void)
{
    unsigned int id;
    __asm__ volatile("mrc p14, 0, %0, c2, c0, 0" : "=r"(id));
    return id == 0x4003u ? 0u : 1u;
}
