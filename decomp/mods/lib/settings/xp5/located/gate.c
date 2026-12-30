/* When the settings engine may touch the SD card or a section's owner on
 * X-Processor 5. The target names the C_REC operation states a live camera
 * reads in REC with no menu. The X-E5 1.12 reads 9 there
 * (ui_current_operation_status[0x46], 0x469d9d4), the only value accepted on
 * it: its other REC states (half press, shooting, movie) are not yet read, so
 * they stay closed. */
#include "../../include/target/fm_settings_platform.h"
#include "window.h"
#include "settings_xp5_located_target.generated.h"
#include "fm_native_state.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"

static volatile int window_runs, window_powering_off;

void FM_SettingsXp5_openWindow(int runs, int powering_off)
{
    window_powering_off = powering_off;
    window_runs = runs;
}

int FM_SettingsGate_idle(void)
{
    const unsigned int status = FM_NativeState_recOperation();
    /* The camera is about to restart or power off: the mode (an open menu included) does not
     * hold a save off. At power off C_REC has already stopped and reads 0 (X-S20 3.30). */
    if (window_runs) {
        if (window_powering_off && !status) return 1;
    } else if (FM_NativeState_mode() != FM_NATIVE_STATE_REC) {
        return 0;
    }
    for (unsigned int i = 0; i < SETTINGS_XP5_LOCATED_SETTINGS_IDLE_STATUSES_COUNT; ++i)
        if (SETTINGS_XP5_LOCATED_SETTINGS_IDLE_STATUSES[i] == status) return 1;
    return 0;
}

int FM_SettingsGate_play(void) { return 0; }
int FM_SettingsGate_inPlay(void) { return 0; }

int FM_SettingsGate_begin(void)
{
    if (window_runs) window_runs--;
    return 1;
}

/* X-E5 1.12, X-S20 3.30: the stock allocator (x70_malloc, x70_calloc) takes a lock owned by a stock task and
 * stops in a loop when a thread the firmware did not register as a task calls it. The SD card worker
 * is created with x70_calloc, so it is created here, on the stock task that starts settings. */
void FM_SettingsPlatform_prepare(void)
{
    if (SETTINGS_XP5_LOCATED_SETTINGS_WORKER_AT_START) (void)FM_Cardio_prepare();
}

void *FM_SettingsPlatform_allocate(unsigned int bytes) { return x70_malloc(bytes); }
void FM_SettingsPlatform_release(void *block) { x70_free(block); }
