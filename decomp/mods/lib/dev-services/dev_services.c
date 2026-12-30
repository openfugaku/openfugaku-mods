#include "fm_dev_services.h"

#ifndef FM_DEVSVC_DEBUG_USB
#define FM_DEVSVC_DEBUG_USB 1
#endif
#ifndef FM_DEVSVC_APO_OFF
#define FM_DEVSVC_APO_OFF 1
#endif
#ifndef FM_DEVSVC_SETTINGS
#define FM_DEVSVC_SETTINGS 0
#endif
#ifndef FM_DEVSVC_BOOT_SECONDS
#define FM_DEVSVC_BOOT_SECONDS 0
#endif

static const struct FM_DevServicesConfig compiled = {
    .debugUsb = FM_DEVSVC_DEBUG_USB,
    .apoOff = FM_DEVSVC_APO_OFF,
    .settings = FM_DEVSVC_SETTINGS,
    .bootSeconds = FM_DEVSVC_BOOT_SECONDS,
};
static const struct FM_DevServicesConfig *cfg;

volatile struct FM_DevMailbox devsvc_mbox = FM_DEV_MAILBOX_INIT;

static uint32_t timer_handle;
static struct FM_DevGuard guard;

static int can(unsigned int group) { return (FM_DevPlatform_capabilities() & group) != 0; }

static void debug_gate_at_install(void)
{
    if (!cfg->debugUsb)
        return;
    if (FM_DevPlatform_setDebugGate() != 0) {
        devsvc_mbox.last_error = FM_DEV_ERR_CFG_PTR;
        return;
    }
    devsvc_mbox.boot_stage |= FM_DEV_BS_DEBUG_USB;
}

static void apo_hold(void)
{
    uint8_t live, source;
    if (!cfg->apoOff || !can(FM_DEV_CAN_APO))
        return;
    FM_DevPlatform_apoRead(&live, &source);
    if (FM_devApoHold(&devsvc_mbox, live, source))
        FM_DevPlatform_apoWriteOff();
}

/* After an RTC-alarm wake: record it. A body whose alarm boot needs the "interval session active" flag loaded that
 * flag with the wake; end the session and set the power-switch boot mode, or the UI parks without taking a picture. */
static void end_wake_interval(void)
{
    volatile struct FM_DevMailbox *m = &devsvc_mbox;
    if (!can(FM_DEV_CAN_ALARM_WAKE) || !FM_DevPlatform_bootedFromAlarm())
        return;
    m->boot_stage |= FM_DEV_BS_WAKE_SEEN;
    if (!can(FM_DEV_CAN_INTERVAL) || !FM_DevPlatform_intervalSessionActive())
        return;
    FM_DevPlatform_endIntervalSession();
    m->boot_stage |= FM_DEV_BS_WAKE_INTERVAL_CLEARED;
    FM_DevPlatform_setPowerSwitchWakeMode();
    m->boot_stage |= FM_DEV_BS_WAKE_MODE2;
}

static void tick(uint32_t handle)
{
    volatile struct FM_DevMailbox *m = &devsvc_mbox;
    (void)handle;
    m->ticks = m->ticks + 1;
    if (cfg->debugUsb)
        (void)FM_DevPlatform_setDebugGate();     /* cheap to keep: a later store load must not take it away */
    apo_hold();
    switch (FM_devGuardTick(m, &guard)) {
    case FM_DEV_GUARD_POST:
        FM_DevPlatform_restartPrepare(m->wake_seconds);
        FM_devGuardPosted(m, &guard);
        m->post_rc = FM_DevPlatform_restartPost();
        break;
    case FM_DEV_GUARD_DIRECT: {
        int32_t rc = can(FM_DEV_CAN_DIRECT_OFF) ? FM_DevPlatform_powerOffNow(m->wake_seconds) : FM_DEV_ERR_NO_DIRECT;
        if (rc != 0)
            FM_devFail(m, rc);
        break;
    }
    default:
        break;
    }
}

void FM_DevServices_installWith(const struct FM_DevServicesConfig *config)
{
    volatile struct FM_DevMailbox *m = &devsvc_mbox;
    if (m->boot_stage & FM_DEV_BS_INSTALLED)     /* never install twice */
        return;
    cfg = config;
    m->boot_stage |= FM_DEV_BS_INSTALLED;
    debug_gate_at_install();
    apo_hold();
    end_wake_interval();
    if (cfg->settings && can(FM_DEV_CAN_SETTINGS)) {
        m->site_word = FM_DevPlatform_uiHookWord();
        m->hook_magic = FM_DEV_SETTINGS_MAGIC;
    }
    if (!FM_DevPlatform_timerReady()) {
        FM_devFail(m, FM_DEV_ERR_TIMER_NOT_READY);
        return;
    }
    if (FM_DevPlatform_startPeriodic(1000, tick, &timer_handle) != 0) {
        FM_devFail(m, FM_DEV_ERR_TIMER_START);
        return;
    }
    m->boot_stage |= FM_DEV_BS_TIMER;
    if (cfg->bootSeconds > 0) {
        m->seconds = cfg->bootSeconds;
        m->state = FM_DEV_ST_ARMED;
        m->boot_stage |= FM_DEV_BS_BOOT_ARMED;
    }
}

void FM_DevServices_install(void)
{
    FM_DevServices_installWith(&compiled);
}

void FM_DevServices_uiStep(void)
{
    volatile struct FM_DevMailbox *m = &devsvc_mbox;
    uint32_t seq, id, v, bank, row, oldb = 0, newb = 0, newi = 0, st = FM_DEV_SS_OK;
    int unmapped;
    if (!cfg || !cfg->settings || !can(FM_DEV_CAN_SETTINGS))
        return;
    m->hook_calls = m->hook_calls + 1;
    seq = m->req_seq;
    if (seq == m->done_seq)
        return;
    id = m->req_id;
    v = m->req_value;
    if (id == FM_DEV_SAVE_REQUEST) {
        if (FM_DevPlatform_saveSettings() != 0)
            st = FM_DEV_SS_LOCK;
    } else if (!FM_devSettingAllowed(id)) {
        st = FM_DEV_SS_ID;
    } else if (v == FM_DEV_QUERY_VALUE) {           /* read only: the getter, no change */
        oldb = newb = FM_DevPlatform_getSetting(id);
        newi = FM_DevPlatform_convertSetting(id, newb, 1, 3, &unmapped);
    } else if (FM_DevPlatform_inMovieMode()) {
        st = FM_DEV_SS_MOVIE;
    } else {
        bank = FM_DevPlatform_convertSetting(id, v, 3, 1, &unmapped);        /* input -> bank: what the stored value will be */
        if (unmapped) {
            st = FM_DEV_SS_UNMAPPED;
        } else {
            row = FM_DevPlatform_convertSetting(id, v, 3, 0, &unmapped);     /* input -> row: what the menu dispatcher takes */
            if (unmapped) {
                st = FM_DEV_SS_UNMAPPED;
            } else {
                oldb = FM_DevPlatform_getSetting(id);
                FM_DevPlatform_applySettingRow(id, row);
                newb = FM_DevPlatform_getSetting(id);
                newi = FM_DevPlatform_convertSetting(id, newb, 1, 3, &unmapped);
                if (newb != bank)
                    st = FM_DEV_SS_DIFF;
            }
        }
    }
    m->old_bank = oldb;
    m->new_bank = newb;
    m->new_input = newi;
    m->status = st;
    FM_DevPlatform_barrier();
    m->done_seq = seq;
}
