#include "fm_event.h"
#include "x70mod.h"
#include "x70_spare_memory.h"
/* Keep the public routine-test entry points in the linked payload. */
X70_SHARED void *spare_memory_probe_entries[] = {
    x70_spare_memory_reserve, x70_spare_memory_reserve_cached,
    x70_spare_memory_release,
};
static void spare_memory_probe_init(void) { __asm__ volatile("" : : "r"(spare_memory_probe_entries) : "memory"); }
FM_ON(FM_BootSettings, spare_memory_probe_init);
