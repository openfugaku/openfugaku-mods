/* Pure decision logic, compiled for the camera and for the host test. */
#include "x70_ota_runtime.h"

int x70_ota_runtime_decide(const struct fm_stage2_boot_record *record,
                           const char *firmware,
                           const int slot_gen[2],
                           struct x70_ota_runtime_plan *plan)
{
    if (!plan) return 0;
    plan->action = X70_OTA_RUNTIME_NONE;
    plan->slot = -1;
    plan->gen = -1;
    plan->chained = 0;
    if (!fm_stage2_record_valid(record, firmware) || !slot_gen) return 0;
    if (slot_gen[record->slot] != (int)record->gen) return 0;
    plan->action = X70_OTA_RUNTIME_CONFIRM;
    if (record->chained) plan->action |= X70_OTA_RUNTIME_PROMOTE;
    plan->slot = (int)record->slot;
    plan->gen = (int)record->gen;
    plan->chained = (int)record->chained;
    return 1;
}
