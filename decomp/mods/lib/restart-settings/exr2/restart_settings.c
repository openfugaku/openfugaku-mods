/* POWER: syscont_request_initial_action0 commits the profile with
 * profile_finalize_counters(1) (prepare, close the record store, flush the
 * backup), and the shutdown ends in syscont_stop_with_power_deadline.
 * A USB restart calls the stock power-off sender, which runs
 * syscont_stop_with_power_deadline alone. Its first call commits the profile
 * here, once, unless POWER's shutdown already did. */
#include "x70mod.h"
#include "../include/fm_restart_settings.h"

extern int profile_finalize_counters(unsigned int close_store);
extern void power_ic_success(void);
extern void syscont_request_initial_action0(void);
extern void syscont_stop_with_power_deadline(void);

static int keep, committed;

void FM_RestartSettingsKeep(void)
{
    keep = 1;
}

static int shutdown_commit(unsigned int close_store)
{
    committed = 1;
    return profile_finalize_counters(close_store);
}
FM_HOOK_CALL(syscont_request_initial_action0, profile_finalize_counters, 1, shutdown_commit);

static void restart_commit(void)
{
    if (keep && !committed) {
        committed = 1;
        (void)profile_finalize_counters(1);
    }
    power_ic_success();
}
FM_HOOK_CALL(syscont_stop_with_power_deadline, power_ic_success, 1, restart_commit);
