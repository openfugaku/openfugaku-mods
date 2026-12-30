/* X70 1.10 extension memory: one main-JPEG recording slot, held only while
 * the extension is loaded. Extensions run from FUJIMOD SET-UP, which releases
 * them when it closes, so no shot and no resource-set change (camera mode)
 * finds the slot held. Otherwise, try spare memory, then borrow an executable
 * block from the stock graphics pool or heap for the loaded image. */
#include <string.h>
#include "x70mod.h"
#include "x70_record_memory.h"
#include "fm_memory_runtime.h"
#include "x70_spare_memory.h"
#include "capture/reccont/record_object_list.h"
#include "../include/fm_extension_memory.h"
#include "extension_x70_110_target.generated.h"

#define UNCACHED EXTENSION_X70_110_UNCACHED_ALIAS
#define MAIN_JPEG_GROUP 34u

static struct x70_record_memory lease;
static unsigned int lent;           /* the aligned base inside the slot */
static struct FM_MemoryRuntime runtime;

static unsigned char *reserve_slot(unsigned int bytes, unsigned int alignment)
{
    static const struct x70_record_memory_limits limits = {0x08000000u, 0x20000000u, 0, 0};
    unsigned int address;

    /* Banks 0 (still) and 1 (advanced filters) give the main JPEG 88 slots. */
    if (record_object_group_state.selected != 0 && record_object_group_state.selected != 1)
        return 0;
    if (x70_record_memory_reserve(MAIN_JPEG_GROUP, &limits, &lease) != 0) {
        memset(&lease, 0, sizeof lease);
        return 0;
    }
    /* Slots start on 32 bytes; align inside the slot. */
    address = lease.address & ~UNCACHED;
    lent = (address + alignment - 1) & ~(alignment - 1);
    if (lent - address > lease.bytes || bytes > lease.bytes - (lent - address)) {
        (void)x70_record_memory_release(&lease);
        memset(&lease, 0, sizeof lease);
        return 0;
    }
    return (unsigned char *)lent;
}

unsigned char *FM_ExtensionMemory_reserve(unsigned int bytes, unsigned int alignment)
{
    unsigned char *base;
    if (lease.code) return 0;
    base = reserve_slot(bytes, alignment);
    if (base) return base;
    base = x70_spare_memory_reserve(bytes, alignment);
    if (base) return (unsigned char *)((unsigned int)base & ~UNCACHED);
    base = FM_MemoryRuntime_acquire(&runtime, bytes, alignment);
    /* Relocations and execution use the checked cached view. */
    if ((unsigned int)base & UNCACHED) {
        FM_MemoryRuntime_release(&runtime, base);
        return 0;
    }
    return base;
}

void FM_ExtensionMemory_release(unsigned char *base)
{
    if (!base) return;
    if (lease.code && (unsigned int)base == lent) {
        (void)x70_record_memory_release(&lease);
        memset(&lease, 0, sizeof lease);
        return;
    }
    if (base == runtime.block) {
        FM_MemoryRuntime_release(&runtime, base);
        return;
    }
    x70_spare_memory_release((void *)((unsigned int)base | UNCACHED));
}
