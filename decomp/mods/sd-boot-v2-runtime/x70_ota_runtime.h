/* Runtime confirmation decision for a boot through EXR II stage 2. */
#ifndef X70_OTA_RUNTIME_H
#define X70_OTA_RUNTIME_H

#include "x70_ota_stage2.h"

enum {
    X70_OTA_RUNTIME_NONE = 0,
    X70_OTA_RUNTIME_CONFIRM = 1,
    X70_OTA_RUNTIME_PROMOTE = 2
};

struct x70_ota_runtime_plan {
    int action;
    int slot;
    int gen;
    int chained;
};

/* 1 when the record names the release in slot_gen and plan is filled; 0 when
 * the record is stale, malformed, from another firmware or names a slot whose
 * manifest does not parse. */
int x70_ota_runtime_decide(const struct fm_stage2_boot_record *record,
                           const char *firmware,
                           const int slot_gen[2],
                           struct x70_ota_runtime_plan *plan);

#endif
