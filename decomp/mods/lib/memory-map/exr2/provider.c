/* The Cortex-R4F has an MPU and no translation tables. Until a provider
 * reads the MPU regions, describe refuses every range here. */
#include "../include/target/fm_memory_map_provider.h"

int FM_MemoryMap_providerGranule(const void *address, struct FM_MemoryMapRun *out)
{
    (void)address;
    (void)out;
    return 0;
}

int FM_MemoryMap_providerAvailable(void)
{
    return 0;
}
