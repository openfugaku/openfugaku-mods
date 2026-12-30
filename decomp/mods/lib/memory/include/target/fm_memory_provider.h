#ifndef FM_MEMORY_PROVIDER_H
#define FM_MEMORY_PROVIDER_H

#include "../fm_memory.h"

struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes,
                                                unsigned int alignment,
                                                enum FM_MemoryShare share,
                                                int lease);
struct FM_MemoryBlock FM_Memory_providerReservePlanned(struct fm_memory_place *places,
                                                       unsigned int count,
                                                       unsigned int bytes,
                                                       unsigned int alignment,
                                                       enum FM_MemoryShare share);
struct FM_MemoryBlock FM_Memory_providerPlannedBlock(const void *storage);
void FM_Memory_providerPlanFaults(struct FM_MemoryPlanFaults *out);
void FM_Memory_providerRelease(struct FM_MemoryBlock block);
/* 1 when block is exactly a device session block this provider lent and
 * still holds: neither released nor withheld. */
int FM_Memory_providerHolds(struct FM_MemoryBlock block);
/* Marks a held device block withheld: providerRelease then ignores it and
 * its bytes stay out of every later reservation. 1 when it is withheld now. */
int FM_Memory_providerWithhold(struct FM_MemoryBlock block);
int FM_Memory_providerAvailable(struct FM_MemoryAvailability *out);
void *FM_Memory_providerHeapAllocate(unsigned int bytes);
void FM_Memory_providerHeapFree(void *block);
const struct FM_MemoryCapabilities *FM_Memory_providerCapabilities(void);
int FM_Memory_providerGuard(void);
int FM_Memory_providerCheck(struct FM_MemoryGuard *out);

/* Serialize the shared heap list. The section is bounded and cannot schedule. */
unsigned int FM_Memory_providerEnter(void);
void FM_Memory_providerLeave(unsigned int token);

#endif
