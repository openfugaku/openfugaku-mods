#ifndef FM_MEMORY_MAP_PROVIDER_H
#define FM_MEMORY_MAP_PROVIDER_H

#include "../fm_memory_map.h"

/* Fills *out with the granule of the mapping that holds address: physical
 * is where address itself goes, and bytes runs from address to the end of
 * the granule (at least 1). 1 when filled, 0 when the tables cannot be read. */
int FM_MemoryMap_providerGranule(const void *address, struct FM_MemoryMapRun *out);
int FM_MemoryMap_providerAvailable(void);

#endif
