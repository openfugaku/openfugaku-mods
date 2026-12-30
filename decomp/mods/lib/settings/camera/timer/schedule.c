#define FM_SETTINGS_PART
#include "fm_event.h"
#include "../../include/target/fm_settings_schedule.h"
#ifdef XPP_SETTINGS_LOOK_PERIOD_MS
#include "../../include/target/fm_settings_platform.h"
#endif
#include "../../include/x70_settings.h"
#include "x70_lifetime.h"

static struct x70_timer settings_timer;
static unsigned int armed;
static volatile int in_pass;
static void settings_timer_run(void);
#ifdef XPP_SETTINGS_LOOK_PERIOD_MS
/* Target switch (xs10-311.json): a save that an open menu or another mode than REC holds off must start within the 0.3 s
 * that stock's switching off leaves it (xpp/gate.c). Between two passes the timer then looks at the gate, a few bytes, and
 * runs the next pass early only when the gate has opened. A capture gets no more passes and, after 0.3 s, no looks. */
static unsigned int looks;
static int look_only(void)
{
    if (looks && looks < x70_settings_period() / XPP_SETTINGS_LOOK_PERIOD_MS && !FM_SettingsGate_idle()) return 1;
    looks = 0;
    return 0;
}
#endif

/* Power-on: the first read and the sections' first values are stepped faster, so saved settings are in effect
 * sooner; bounded, so without a card the usual period returns. */
static unsigned int period(void)
{
#ifdef XPP_SETTINGS_BOOT_PERIOD_MS
    static unsigned short quick;
    if (quick < 8000u / XPP_SETTINGS_BOOT_PERIOD_MS && x70_settings_booting()) {
        ++quick;
        return XPP_SETTINGS_BOOT_PERIOD_MS;
    }
#endif
#ifdef XPP_SETTINGS_LOOK_PERIOD_MS
    if (looks || (FM_NativeSettingsSavePending() && !x70_settings_inflight() && FM_SettingsGate_waits())) {
        ++looks;
        return XPP_SETTINGS_LOOK_PERIOD_MS;
    }
#endif
    return x70_settings_period();
}

/* While draining, only a job in flight keeps the timer running. */
static int work_left(void)
{
    return x70_settings_draining ? x70_settings_inflight() : x70_settings_pending();
}

/* Claim the one pending run before starting its timer: schedule callers on
 * other tasks and this timer's own re-arm must not both pass an armed
 * check (armed is set only after the stock start returns) and start two
 * one-shot timers on the same struct, overwriting the first handle. */
static int arm_timer(void)
{
    int status;
    if (!__sync_bool_compare_and_swap(&armed, 0, 1)) return 0;
    status = x70_timer_start(&settings_timer, X70_TIMER_ONESHOT,
                             period(),
                             settings_timer_run);
    if (status) {
        __sync_lock_release(&armed);
        x70_settings_schedule_failed(status);
    }
    return status;
}

static void settings_timer_run(void)
{
    in_pass = 1;
    __sync_synchronize();       /* pairs with drain(): it sees this pass, or the pass sees the drain */
    __sync_lock_release(&armed);
#ifdef XPP_SETTINGS_LOOK_PERIOD_MS
    if (!look_only())
#endif
    x70_settings_run();
    if (work_left()) (void)arm_timer();
    __sync_synchronize();
    in_pass = 0;
}

/* Lifetime drain, before a runtime ROLLBACK or TEARDOWN: let the card job in flight finish, drop the
 * saves that have not started, and stop the timer, so none of this code runs afterwards. */
static int drain(void *context)
{
    (void)context;
    x70_settings_draining = 1;
    __sync_synchronize();
    if (in_pass) return 1;
    if (x70_settings_inflight()) {
        if (!armed) (void)x70_settings_schedule();
        return 1;
    }
    (void)x70_timer_stop(&settings_timer);
    __sync_lock_release(&armed);
    return 0;
}

static struct x70_lifetime_drain settings_drain = {0, drain, 0};

int x70_settings_schedule(void)
{
    static int registered;
    if (!x70_settings_period()) return 0;
    if (x70_settings_draining && !x70_settings_inflight()) return 0;
    if (!registered) registered = !x70_lifetime_drain_register(&settings_drain);
    return arm_timer();
}
