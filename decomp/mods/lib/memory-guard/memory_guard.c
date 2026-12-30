/* A stock store into memory FujiMod believes free corrupts mods silently,
 * or is silently undone by the next owner. The memory service keeps canary
 * words over its free bytes; this checks them when the camera leaves one
 * mode for another, the points where stock starts and ends the paths
 * (movie, playback, RAW CONVERSION, Wi-Fi) a boot-to-REC watch never saw. */
#include "fm_memory_guard.h"
#include "fm_camera_state.h"
#include "fm_event.h"
#include "fm_log.h"
#include "fm_memory.h"

static unsigned int seen_damaged, seen_reserved;
static unsigned int seen_plan_faults;
static int last_mode = -2;

static unsigned int saturate(unsigned int value)
{
    return value > 0xffffu ? 0xffffu : value;
}

/* A planned borrow the code's own declaration refused: a bug, never a full memory. */
static void check_plan(void)
{
    struct FM_MemoryPlanFaults faults;
    FM_Memory_planFaults(&faults);
    if (faults.count == seen_plan_faults) return;
    seen_plan_faults = faults.count;
    FM_LOG(Memory_Plan_Fault, faults.place, faults.holder, saturate(faults.count) | (unsigned int)faults.first << 16);
}

void FM_MemoryGuard_check(void)
{
    struct FM_MemoryGuard guard;
    check_plan();
    if (!FM_Memory_checkFree(&guard)) return;
    FM_LOG(Memory_Guard_Check, guard.first_damaged, guard.guarded_bytes,
           saturate(guard.damaged_words) | saturate(guard.reserved_damaged) << 16);
    if (guard.damaged_words == seen_damaged && guard.reserved_damaged == seen_reserved) return;
    seen_damaged = guard.damaged_words;
    seen_reserved = guard.reserved_damaged;
    if (guard.damaged_words || guard.reserved_damaged)
        FM_LOG(Memory_Guard_Damage, guard.first_damaged, guard.found, last_mode);
}

static void armed(void)
{
    if (FM_Memory_guardFree()) FM_MemoryGuard_check();
}
FM_ON(FM_BootBackground, armed);

static void mode_changed(void)
{
    int mode = FM_CameraState_mode();
    if (mode == last_mode) return;
    last_mode = mode;
    FM_MemoryGuard_check();
}
FM_ON(FM_CameraStateChanged, mode_changed);
