/* lib/memory xpp/stock-heap: FM_Memory_heapAllocate from the camera's own allocator.
 *
 * malloc and free are the firmware's (located per body; on the X-Pro3 2.00 the dlmalloc wrappers 0x12a1bb4 /
 * 0x12a1bd4, which take the allocator's own lock, so any task may call them: olakiril's lut-films-xp4 allocated its
 * tables and .cube nodes there from a timer on the owner's camera, 2026-12-12 .. 14). The heap is switched on at the
 * first boot event, before any mod's FM_BootSettings work that could ask for it; blocks a mod does not free stay the
 * camera's until power-off, as stock's own. */
#include "../../include/target/fm_memory_provider.h"
#include "fm_event.h"

extern void *malloc(unsigned int bytes);
extern void free(void *block);

void *FM_Memory_providerHeapAllocate(unsigned int bytes) { return malloc(bytes); }
void FM_Memory_providerHeapFree(void *block) { free(block); }

void FM_Memory_stockHeapStart(void) { FM_Memory_setHeapRelease(FM_Memory_providerHeapFree); }
FM_ON(FM_BootSettings, FM_Memory_stockHeapStart);
