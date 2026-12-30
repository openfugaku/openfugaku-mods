/* lib/memory xpp/no-heap: a body without a located allocator has no heap; FM_Memory_heapAllocate returns 0. */
#include "../../include/target/fm_memory_provider.h"

void *FM_Memory_providerHeapAllocate(unsigned int bytes) { (void)bytes; return 0; }
void FM_Memory_providerHeapFree(void *block) { (void)block; }
