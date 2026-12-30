/* Power-request provider of lib/dev-services, selected for the X-T3 5.11.
 *
 * The X-T3 restart is the camera's own power-off request, posted the way its menu power-off posts it, with a wake
 * deadline `wake_seconds` ahead. The stock power-off then programs the RTC alarm and cuts power, and the alarm powers
 * the camera on by itself. Which firmware that power-on starts is the boot ROM's and internal flash block 0's choice:
 * with the SD autostart patch installed (mods/sd-autostart) and a valid SD card build in the slot it is the SD card
 * build, otherwise the installed firmware.
 *
 * Stock parks an alarm wake unless its timed-wake flag is set (power_alarm_wake_decision), so an SD card build with
 * this provider replaces that one call: an alarm wake stock would park boots like a power-switch boot. The hook is a
 * word of the RAM image the SD card build loads; the installed firmware keeps parking, so without the SD autostart
 * patch the camera wakes, parks and stays off until the owner switches it on.
 *
 * Capabilities: the alarm-wake record only. Auto Power Off, the direct power-off of stage 2, the interval-session
 * clean-up and the settings requests are not located on this body; the service never calls their operations, and
 * they are defined below only to refuse. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_lifetime.h"
#include "fm_dev_services_logic.h"
#include "../../../../include/fm_dev_services.h"

typedef unsigned int u32;

/* ---- stock symbols (decomp/mods/targets/xt3-511.json) ---- */
extern unsigned char read_cfgdata_byte(unsigned int offset);                  /* configuration store byte */
extern void write_cfgdata_byte_ram(unsigned int offset, unsigned int value);  /* RAM copy only; never flushed here */
extern u32 dispatch_current_task(void);                /* the sender id stock request builders put in a header */
extern int dispatch_send_message(u32 queue, u32 *header);   /* copies the header and its payload inline */
extern u32 ui_allocate_event_token(u32 tag);           /* the stock power-off asks it for tag 0x01020000 */
extern u32 power_rtc_counter(void);                    /* the power controller's seconds counter, registers 0x22/0x23 */
extern int power_boot_decision(void);                  /* the kernel's start-up choice by boot reason: 0 parks */
extern int power_alarm_wake_decision(void);            /* its RTC-alarm branch: 0 parks */
extern void power_timed_wake_end(void);                /* clears the timed-wake flag of the power header, if set */
extern void power_alarm_disable(void);                 /* clears the RTC alarm's enable bit */
extern void power_wake_mode_set(unsigned int mode);    /* 0 is what a power-switch boot stores */

/* The loader's hand-off as the kernel keeps it: the boot reason (power register 0x10), whether the retained power
 * header was valid, and the header's 16 bytes. */
struct BootPower {
    u32 reason;
    u32 headerValid;
    unsigned char header[16];
};
extern const volatile struct BootPower boot_power;

#define CFG_DEBUG_USB 0xF7u          /* configuration store key: the debug-USB gate */
#define POWER_QUEUE 2u               /* the system controller's queue */
#define POWER_MESSAGE 3u             /* message id the stock request sender 0x01dd0a20 uses */
#define POWER_REQUEST 0x86u          /* power off; the sender 0x01dd1170 turns the power key's 0x119 into it */
#define POWER_TOKEN_TAG 0x01020000u  /* what the menu power-off 0x01baa160 passes to the token allocator */
#define BOOT_REASON_ALARM 0x10u      /* boot reason bit: the RTC alarm powered the camera on */
#define HEADER_ALARM_ROUNDS 13       /* header byte: 65536 s rounds a long alarm still has to count */
#define CFG_SCHEDULED_WAKE 0x3B5u    /* configuration store key: stock's own scheduled wake decides alone */
#define ALARM_BRANCH_CALL 0xC0u      /* power_boot_decision's `bl power_alarm_wake_decision` (stock word 0xEB0002D9) */

/* The request record as the sender posts it: {request, unused, wake deadline, token}. The deadline is a value of the
 * power controller's seconds counter; the stock power-off (0x01f10cf0) stores it in the retained power header and
 * arms the RTC alarm with its distance from the counter. The payload is copied into the message, and firing is
 * latched, so the record is written once. */
static volatile u32 power_req[4];

static struct x70_timer tick_timer;
static void (*service_tick)(uint32_t);

static void timer_tick(void) { service_tick(0); }

int FM_DevPlatform_timerReady(void) { return 1; }   /* the start below reports a timer service that is not up */

int FM_DevPlatform_startPeriodic(uint32_t milliseconds, void (*tick)(uint32_t), uint32_t *handle)
{
    (void)handle;
    service_tick = tick;
    return x70_timer_start(&tick_timer, X70_TIMER_PERIODIC, milliseconds, timer_tick);
}

/* The gate in the RAM copy of the configuration store, as the X-T4 provider sets it: written only when it differs, and
 * never flushed to the store's flash block. */
int FM_DevPlatform_setDebugGate(void)
{
    if (read_cfgdata_byte(CFG_DEBUG_USB) != 1)
        write_cfgdata_byte_ram(CFG_DEBUG_USB, 1);
    return 0;
}

void FM_DevPlatform_restartPrepare(uint32_t wake_seconds)
{
    power_req[0] = POWER_REQUEST;
    power_req[1] = 0;
    power_req[2] = power_rtc_counter() + wake_seconds;
    power_req[3] = ui_allocate_event_token(POWER_TOKEN_TAG);
}

int32_t FM_DevPlatform_restartPost(void)
{
    u32 header[3];     /* id, sender task, 2; size; payload */
    header[0] = POWER_MESSAGE | (dispatch_current_task() & 0xFFu) << 16 | 2u << 24;
    header[1] = sizeof power_req;
    header[2] = (u32)(uintptr_t)power_req;
    return dispatch_send_message(POWER_QUEUE, header);
}

int FM_DevPlatform_bootedFromAlarm(void) { return (boot_power.reason & BOOT_REASON_ALARM) != 0; }

unsigned int FM_DevPlatform_capabilities(void) { return FM_DEV_CAN_ALARM_WAKE; }

/* Refusals of the groups this body lacks; never called (see the top of this file). */
void FM_DevPlatform_apoRead(uint8_t *live, uint8_t *source) { *live = *source = FM_DEV_APO_OFF_VALUE; }
void FM_DevPlatform_apoWriteOff(void) {}
int32_t FM_DevPlatform_powerOffNow(uint32_t wake_seconds) { (void)wake_seconds; return FM_DEV_ERR_NO_DIRECT; }
int FM_DevPlatform_intervalSessionActive(void) { return 0; }
void FM_DevPlatform_endIntervalSession(void) {}
void FM_DevPlatform_setPowerSwitchWakeMode(void) {}
uint32_t FM_DevPlatform_uiHookWord(void) { return 0; }
int FM_DevPlatform_inMovieMode(void) { return 1; }
uint32_t FM_DevPlatform_convertSetting(uint32_t id, uint32_t value, uint32_t from_kind, uint32_t to_kind, int *unmapped)
{
    (void)id; (void)from_kind; (void)to_kind;
    *unmapped = 1;
    return value;
}
uint32_t FM_DevPlatform_getSetting(uint32_t id) { (void)id; return 0; }
void FM_DevPlatform_applySettingRow(uint32_t id, uint32_t row) { (void)id; (void)row; }
int FM_DevPlatform_saveSettings(void) { return 1; }
void FM_DevPlatform_barrier(void) {}

/* Replaces the call the kernel's boot decision makes on an RTC-alarm wake. Stock decides first. Its 0 stays a park in
 * two cases stock owns: a long alarm that has rounds left to count (stock has just re-armed it), and the scheduled
 * wake of configuration key 0x3B5. Any other alarm wake stock would park is the restart this provider requested, and
 * it boots as the power-switch branch of the same routine does: timed-wake flag and alarm cleared, wake mode 0.
 * Runs on core 0 before the scheduler starts; it uses no mod data. */
__attribute__((used, noinline)) int FM_DevServices_alarmWakeDecision(void)
{
    int counting = boot_power.headerValid == 1 && boot_power.header[HEADER_ALARM_ROUNDS] != 0;
    int boot = power_alarm_wake_decision();
    if (boot || counting || read_cfgdata_byte(CFG_SCHEDULED_WAKE) == 1)
        return boot;
    power_timed_wake_end();
    power_alarm_disable();
    power_wake_mode_set(0);
    return 1;
}
FM_HOOK_BL((unsigned int)power_boot_decision + ALARM_BRANCH_CALL, FM_DevServices_alarmWakeDecision);

/* Installs once the settings sections have started (the XP4 late start on the UI task, in REC). */
FM_ON(FM_BootSettings, FM_DevServices_install);
