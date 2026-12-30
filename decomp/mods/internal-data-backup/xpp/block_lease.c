/* The backup's block as a cached spare-memory lease (lib/spare-memory), for the length of one job: for a body whose
 * native heap cannot spare 128 KiB while its menu is open. The allocator returns 0 when there is no room. */
#include "x70_spare_memory.h"
#include "backup.h"

FM_MEMORY_PLAN(block_plan, "internal-data-backup/block", FM_PLAN_FEATURE, FM_PLAN_MENU | FM_PLAN_STORAGE, "",
               FM_PLAN_CACHED, FM_BACKUP_BLOCK_BYTES, FM_BACKUP_ALIGNMENT, 1);
static void *lease;

void *FM_InternalBackup_blockTake(void)
{
    lease = FM_PLAN_RESERVE(block_plan, FM_BACKUP_BLOCK_BYTES);
    return lease;
}

void FM_InternalBackup_blockGive(void)
{
    x70_spare_memory_release(lease);
    lease = 0;
}
