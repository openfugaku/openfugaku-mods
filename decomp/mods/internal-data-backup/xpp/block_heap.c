/* The backup's block from the native heap, for the length of one job. The extra bytes align it. */
#include <stdint.h>
#include "x70_lifetime.h"
#include "backup.h"

static void *allocation;

void *FM_InternalBackup_blockTake(void)
{
    allocation = x70_malloc(FM_BACKUP_BLOCK_BYTES + FM_BACKUP_ALIGNMENT - 1);
    return (void *)(((uintptr_t)allocation + FM_BACKUP_ALIGNMENT - 1u) & ~(uintptr_t)(FM_BACKUP_ALIGNMENT - 1u));
}

void FM_InternalBackup_blockGive(void)
{
    x70_free(allocation);
    allocation = 0;
}
