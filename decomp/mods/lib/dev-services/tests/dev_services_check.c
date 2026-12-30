/* Contract check of the service over a fake camera: the order of the camera operations, the latch and stage 2, the
 * alarm-wake clean-up, the settings protocol and a provider without the optional groups. */
#include <assert.h>
#include <string.h>
#include "fm_dev_services.h"


static char log_[256];
static void note(char c) { size_t n = strlen(log_); log_[n] = c; log_[n + 1] = 0; }
static int timer_ready = 1, timer_rc, gate_rc, alarm, interval, post_rc, direct_rc, apo_live = 0, apo_source = 0;
static void (*tick_cb)(uint32_t);
static uint32_t movie, saves, bank, barriers;
static int lock_fails, ignore_apply;
static unsigned int caps = FM_DEV_CAN_ALL;

/* The service calls a group's operations only when the provider has the group. */
static void needs(unsigned int group) { assert(caps & group); }

unsigned int FM_DevPlatform_capabilities(void) { return caps; }

int FM_DevPlatform_timerReady(void) { return timer_ready; }
int FM_DevPlatform_startPeriodic(uint32_t ms, void (*tick)(uint32_t), uint32_t *handle) { (void)handle; assert(ms == 1000); tick_cb = tick; note('T'); return timer_rc; }
int FM_DevPlatform_setDebugGate(void) { note('G'); return gate_rc; }
void FM_DevPlatform_apoRead(uint8_t *live, uint8_t *source) { needs(FM_DEV_CAN_APO); *live = (uint8_t)apo_live; *source = (uint8_t)apo_source; }
void FM_DevPlatform_apoWriteOff(void) { needs(FM_DEV_CAN_APO); note('A'); apo_live = apo_source = 5; }
void FM_DevPlatform_restartPrepare(uint32_t wake) { assert(wake == 2); note('p'); }
int32_t FM_DevPlatform_restartPost(void) { note('q'); return post_rc; }
int32_t FM_DevPlatform_powerOffNow(uint32_t wake) { needs(FM_DEV_CAN_DIRECT_OFF); assert(wake == 2); note('d'); return direct_rc; }
int FM_DevPlatform_bootedFromAlarm(void) { needs(FM_DEV_CAN_ALARM_WAKE); return alarm; }
int FM_DevPlatform_intervalSessionActive(void) { needs(FM_DEV_CAN_INTERVAL); return interval; }
void FM_DevPlatform_endIntervalSession(void) { needs(FM_DEV_CAN_INTERVAL); note('e'); }
void FM_DevPlatform_setPowerSwitchWakeMode(void) { needs(FM_DEV_CAN_INTERVAL); note('m'); }
uint32_t FM_DevPlatform_uiHookWord(void) { needs(FM_DEV_CAN_SETTINGS); return 0xEBA8940Au; }
int FM_DevPlatform_inMovieMode(void) { needs(FM_DEV_CAN_SETTINGS); return (int)movie; }
uint32_t FM_DevPlatform_convertSetting(uint32_t id, uint32_t v, uint32_t from, uint32_t to, int *unmapped)
{
    (void)id;
    needs(FM_DEV_CAN_SETTINGS);
    *unmapped = from == 3 && (v == 99 || (v == 98 && to == 0));
    if (*unmapped) return 0;
    if (from == 3 && to == 1) return v + 5;
    if (from == 1 && to == 3) return v - 5;
    return v;
}
uint32_t FM_DevPlatform_getSetting(uint32_t id) { (void)id; needs(FM_DEV_CAN_SETTINGS); return bank; }
void FM_DevPlatform_applySettingRow(uint32_t id, uint32_t row)
{
    (void)id;
    needs(FM_DEV_CAN_SETTINGS);
    if (!ignore_apply) bank = row + 5;
    note('a');
}
int FM_DevPlatform_saveSettings(void)
{
    needs(FM_DEV_CAN_SETTINGS);
    if (lock_fails) return 1;
    saves++;
    return 0;
}
void FM_DevPlatform_barrier(void)
{
    needs(FM_DEV_CAN_SETTINGS);
    assert(devsvc_mbox.done_seq != devsvc_mbox.req_seq);
    barriers++;
    note('b');
}

static struct FM_DevServicesConfig config = {1, 1, 1, 0};
static void install(void) { FM_DevServices_installWith(&config); }

static void fresh(void)
{
    struct FM_DevMailbox init = FM_DEV_MAILBOX_INIT;
    devsvc_mbox = init;
    log_[0] = 0;
    timer_ready = 1; timer_rc = gate_rc = alarm = interval = post_rc = direct_rc = apo_live = apo_source = 0;
    tick_cb = 0;
}

static void request(uint32_t id, uint32_t value, uint32_t seq)
{
    devsvc_mbox.req_id = id;
    devsvc_mbox.req_value = value;
    devsvc_mbox.req_seq = seq;
    FM_DevServices_uiStep();
    assert(devsvc_mbox.done_seq == seq && barriers == seq);
}

static void settings_protocol(void)
{
    volatile struct FM_DevMailbox *m = &devsvc_mbox;
    config.settings = 1;
    fresh();
    install();
    log_[0] = 0;
    bank = 5;
    request(0x42E, 14, 0);                       /* no new request */
    assert(m->hook_calls == 1 && !log_[0]);
    request(0x42E, 14, 1);
    assert(m->status == FM_DEV_SS_OK && m->old_bank == 5 && m->new_bank == 19 && m->new_input == 14);
    request(0x42E, 14, 1);                       /* served once */
    assert(bank == 19 && m->hook_calls == 3 && !strcmp(log_, "ab"));
    request(0x42E, FM_DEV_QUERY_VALUE, 2);
    assert(m->status == FM_DEV_SS_OK && m->new_input == 14 && m->old_bank == 19 && bank == 19);
    request(0x1A, 1, 3);
    assert(m->status == FM_DEV_SS_ID && m->new_bank == 0);
    request(0x42E, 99, 4);                       /* bank conversion fails */
    assert(m->status == FM_DEV_SS_UNMAPPED && bank == 19);
    request(0x42E, 98, 5);                       /* row conversion fails */
    assert(m->status == FM_DEV_SS_UNMAPPED && bank == 19 && !strcmp(log_, "abbbbb"));
    request(0x42E, 0, 6);
    assert(m->status == FM_DEV_SS_OK && bank == 5);
    movie = 1;
    request(0x42E, 14, 7);
    assert(m->status == FM_DEV_SS_MOVIE && bank == 5);
    request(0x42E, FM_DEV_QUERY_VALUE, 8);
    assert(m->status == FM_DEV_SS_OK && m->new_bank == 5);
    movie = 0;
    request(FM_DEV_SAVE_REQUEST, 0, 9);
    assert(m->status == FM_DEV_SS_OK && saves == 1);
    lock_fails = 1;
    request(FM_DEV_SAVE_REQUEST, 0, 10);
    assert(m->status == FM_DEV_SS_LOCK && saves == 1);
    ignore_apply = 1;
    request(0x42E, 14, 11);
    assert(m->status == FM_DEV_SS_DIFF && m->new_bank == 5 && m->new_input == 0);
}

int main(void)
{
    int i;
    /* The firmware hooks use the compiled defaults. A UI step before install is harmless. */
    FM_DevServices_uiStep();
    assert(devsvc_mbox.hook_calls == 0);
    FM_DevServices_install();
    assert(!strcmp(log_, "GAT") && tick_cb && devsvc_mbox.hook_magic == 0);


    /* a clean install with everything on: gate, APO, timer in this order, settings served */
    fresh();
    install();
    assert(!strcmp(log_, "GAT"));
    assert(devsvc_mbox.boot_stage == (FM_DEV_BS_INSTALLED | FM_DEV_BS_DEBUG_USB | FM_DEV_BS_APO_OFF | (1u << 8) | FM_DEV_BS_TIMER));
    assert(devsvc_mbox.hook_magic == FM_DEV_SETTINGS_MAGIC && devsvc_mbox.site_word == 0xEBA8940Au);
    install();                          /* once */
    assert(!strcmp(log_, "GAT"));

    /* ticks: count, gate, then the guard: arm, count down, stage 1 in the order prepare, latch, post */
    log_[0] = 0;
    devsvc_mbox.state = FM_DEV_ST_ARMED;
    devsvc_mbox.seconds = 2;
    tick_cb(0);
    assert(devsvc_mbox.ticks == 1 && devsvc_mbox.seconds == 1 && !strcmp(log_, "G"));
    tick_cb(0);
    assert(!strcmp(log_, "GGpq") && devsvc_mbox.state == FM_DEV_ST_FIRING && devsvc_mbox.fire_stage == 1 && devsvc_mbox.post_rc == 0);
    devsvc_mbox.state = FM_DEV_ST_ARMED;                  /* latched: no second post */
    devsvc_mbox.seconds = 1;
    for (i = 0; i < 9; i++) tick_cb(0);
    assert(devsvc_mbox.fire_stage == 1 && !strchr(log_ + 4, 'd'));
    tick_cb(0);                                         /* the tenth tick: stage 2 */
    assert(devsvc_mbox.fire_stage == 2 && log_[strlen(log_) - 1] == 'd');

    /* stage 2 that comes back is a failure */
    fresh(); install();
    devsvc_mbox.state = FM_DEV_ST_ARMED; devsvc_mbox.seconds = 1; direct_rc = FM_DEV_ERR_RETURNED;
    tick_cb(0);
    for (i = 0; i < 10; i++) tick_cb(0);
    assert(devsvc_mbox.state == FM_DEV_ST_FAILED && devsvc_mbox.last_error == FM_DEV_ERR_RETURNED);

    /* alarm wake: reason seen, session ended before the mode is set, bits in order */
    fresh(); alarm = 1; interval = 1;
    install();
    assert(!strcmp(log_, "GAemT"));
    assert((devsvc_mbox.boot_stage & 0xE0) == 0xE0);
    fresh(); alarm = 1; interval = 0;
    install();
    assert(!strcmp(log_, "GAT") && (devsvc_mbox.boot_stage & 0xE0) == FM_DEV_BS_WAKE_SEEN);

    /* install failures */
    fresh(); timer_ready = 0; install();
    assert(devsvc_mbox.last_error == FM_DEV_ERR_TIMER_NOT_READY && devsvc_mbox.state == FM_DEV_ST_FAILED && !tick_cb);
    fresh(); timer_rc = 1; install();
    assert(devsvc_mbox.last_error == FM_DEV_ERR_TIMER_START);
    fresh(); gate_rc = 1; install();
    assert(devsvc_mbox.last_error == FM_DEV_ERR_CFG_PTR && !(devsvc_mbox.boot_stage & FM_DEV_BS_DEBUG_USB) && tick_cb);

    /* options off: no gate, no APO writes, no settings, armed at boot */
    config.debugUsb = 0; config.apoOff = 0; config.settings = 0; config.bootSeconds = 30;
    fresh(); install();
    assert(!strcmp(log_, "T") && devsvc_mbox.hook_magic == 0 && devsvc_mbox.site_word == 0);
    assert(devsvc_mbox.state == FM_DEV_ST_ARMED && devsvc_mbox.seconds == 30 && (devsvc_mbox.boot_stage & FM_DEV_BS_BOOT_ARMED));
    devsvc_mbox.req_id = 0x42E; devsvc_mbox.req_value = 14; devsvc_mbox.req_seq = 1;
    FM_DevServices_uiStep();                            /* settings off: the hook is a pass-through */
    assert(devsvc_mbox.done_seq == 0 && devsvc_mbox.hook_calls == 0 && bank == 0);

    settings_protocol();

    /* a provider with only the restart request (no optional group): every option on, yet no APO, no alarm-wake
     * record or clean-up, no settings; stage 1 posts, and stage 2 fails without a direct power-off */
    caps = 0;
    config.debugUsb = 1; config.apoOff = 1; config.settings = 1; config.bootSeconds = 0;
    fresh(); alarm = 1; interval = 1;
    install();
    assert(!strcmp(log_, "GT"));
    assert(devsvc_mbox.boot_stage == (FM_DEV_BS_INSTALLED | FM_DEV_BS_DEBUG_USB | FM_DEV_BS_TIMER));
    assert(devsvc_mbox.hook_magic == 0 && devsvc_mbox.site_word == 0);
    devsvc_mbox.req_id = 0x42E; devsvc_mbox.req_value = 14; devsvc_mbox.req_seq = 1;
    FM_DevServices_uiStep();
    assert(devsvc_mbox.done_seq == 0 && devsvc_mbox.hook_calls == 0);
    log_[0] = 0;
    devsvc_mbox.state = FM_DEV_ST_ARMED; devsvc_mbox.seconds = 1;
    tick_cb(0);
    assert(!strcmp(log_, "Gpq") && devsvc_mbox.fire_stage == 1 && devsvc_mbox.state == FM_DEV_ST_FIRING);
    for (i = 0; i < 10; i++) tick_cb(0);
    assert(devsvc_mbox.state == FM_DEV_ST_FAILED && devsvc_mbox.last_error == FM_DEV_ERR_NO_DIRECT);
    assert(!strchr(log_, 'd') && !strchr(log_, 'A'));

    /* a provider that reports an alarm wake and has no interval session to end (the X-T3): the wake is recorded,
     * nothing is cleaned up */
    caps = FM_DEV_CAN_ALARM_WAKE;
    config.apoOff = 0; config.settings = 0;
    fresh(); alarm = 1; interval = 1;
    install();
    assert(devsvc_mbox.boot_stage == (FM_DEV_BS_INSTALLED | FM_DEV_BS_DEBUG_USB | FM_DEV_BS_TIMER | FM_DEV_BS_WAKE_SEEN));
    assert(!strchr(log_, 'e') && !strchr(log_, 'm'));
    fresh(); alarm = 0;
    install();
    assert(!(devsvc_mbox.boot_stage & FM_DEV_BS_WAKE_SEEN));
    return 0;
}
