/* X-T4 2.12 provider of lib/dev-services. Stock functions are called by address (ARM state; the hook words are checked
 * against the stock image when the mod is linked). */
#include "x70mod.h"
#include "fm_dev_services_logic.h"
#include "../../../include/fm_dev_services.h"

typedef unsigned int u32;
typedef int i32;

/* ---- stock symbols (facts.json names; the address is in the comment) ---- */
extern volatile u32 cfgstore_base_ptr;   /* pointer to the RAM copy of the configuration store (0x017B2764) */
extern i32 software_timer_start(u32 ms, unsigned repeat, void (*callback)(uint32_t), uint32_t *handle);   /* 0x0125C690 */
extern i32 dispatch_send_message(u32 queue, u32 *header);     /* 0x0127E784: header = {id u16, sender task u8, 2 u8, size u32, ptr u32}; the payload is copied inline */
extern u32 dispatch_current_task(void);                      /* 0x0127DC18: the sender id the stock posters put in the header; nonzero inside a task */
extern i32 dispatch_wait_reserved_timed(u32 id, u32 timeout);   /* 0x0127E350: takes a mutex, 0 when taken */
extern u32 uicom_map_setting_code(u32 id, u32 value, u32 from_kind, u32 to_kind);   /* 0x01022F7C: kinds 0 row, 1 bank, 2 col1, 3 INPUT */
extern void setp_apply_row(u32 id, u32 row);                 /* 0x020517FC: the dispatcher the UI state machine calls on a menu change */
extern u32 setp_get(u32 id, u32 bank);                       /* 0x010210B8 */

/* ---- stock addresses without a name yet ---- */
#define CFG_DEBUG_USB 0xF7u                                       /* cfg byte: the debug-USB gate */
#define APO_SETTING  ((volatile unsigned char *)0x01ACA64Fu)      /* menu Auto Power Off: 0 2 min, 1 5 min, 2 1 min, 3 30 s, 4 15 s, >= 5 off; re-read at every timer re-arm */
#define APO_SOURCE   ((volatile unsigned char *)0x01B84413u)      /* the settings block the live byte is periodically copied back from; writing only the live byte is undone within milliseconds */
#define SYSCONT_PTR  ((volatile u32 *)0x02D16938u)                /* the system controller's message buffer pointer (read by the power-off) */
#define TIMER_READY  ((volatile unsigned char *)0x017AD358u)      /* the stock timer service: 1 = running */
#define RTC_SECONDS  ((u32 (*)(void))0x011D708Cu)                 /* seconds since 2000 from the power controller registers 0x23/0x24 */
#define POWER_OFF    ((void (*)(void))0x0225BDB0u)                /* the stock power-off: alarm registers, retained profile, cut; never returns */
#define HDR_FLAGS    ((volatile unsigned char *)0x01B8426Cu)      /* power-controller header image 0x01B84268, byte 4: flags. 0x20 = an alarm wake may boot: the early boot stage boots on an RTC-alarm wake only with it set and the deadline (bytes 0-3) reached; otherwise the camera parks. The stock power-off writes only the deadline */
#define HDR_WAKE_BOOT 0x20u
#define BOOT_REASON   ((volatile u32 *)0x00082C1Cu)               /* 0x10 = RTC-alarm wake */
#define BOOT_REASON_ALARM 0x10u
#define INTERVAL_BYTE ((volatile unsigned char *)0x01ACA4A8u)     /* settings bank 0 byte 4; bit 5 = setting 0x3CE "interval session active" */
#define SET_SETTING   ((void (*)(u32, u32, u32))0x01021098u)      /* stock settings setter (id, value, bank); for 0x3CE it also rewrites the master header 0x01B84268 and pushes it to power registers 0x1F-0x22 */
#define SET_WAKE_MODE ((void (*)(u32))0x011D71A0u)                /* stores the wake mode byte 0x01790EC5: 1 = alarm wake, 2 = power-switch boot (read by the UI entry) */
#define CFG_INTERVAL_ON 0x3CEu
#define CFG_INTERVAL_SHOTS 0x3CCu
#define POWER_REQUEST 0x86u     /* the request the stock sender turns the power key message 0x119 into */

/* ---- hook sites ---- */
#define INSTALL_SITE 0x0129092Cu                                  /* a BL in the boot step sequence, right after the settings-section load (0x0129091C, which the flash loader owns); stock word 0xEBFFF482 */
#define STEP_CALL    ((u32 (*)(u32, u32, u32, u32))0x0128DB3Cu)   /* what that BL calls (a boot progress marker) */
#define UI_SITE        0x01E5D76Cu                                /* the BL that ends every iteration of the UI task loop; stock word 0xEBFF2E7E */
#define UI_STEP        ((u32 (*)(void))0x01E2916Cu)               /* the per-message step the BL called: lock, state machine, unlock */
#define CONVERT_BAD    ((volatile unsigned char *)0x01786AACu)    /* NOT sticky: every conversion call that finds the value assigns it, and it is 1 only when nothing matched, so check it after each call */
#define INPUT_MODE     ((volatile unsigned char *)0x01AF2808u)    /* '-' (0x2D) = movie mode */
#define MODE_MOVIE     0x2Du
#define SAVE_IMAGE     ((u32 (*)(void))0x01269584u)               /* copies the RAM settings master (header 0x01B84268 + data) to a staging buffer and, only if it differs from the flash mirror, calls the NOR writer. It resets nothing.
                                                                   * NEVER the factory-reset path next to it (0x01269D10): that one loads the FACTORY DEFAULTS into the master first and then saves them, so calling it wipes the user's settings. */
#define LOCK_GIVE      ((void (*)(u32))0x0127E3A0u)               /* releases a mutex taken with dispatch_wait_reserved_timed */
#define SETTINGS_MUTEX 0x29u

/* The message payload, read by the system controller after we return: {request, unused, deadline, 0}. Static; never
 * written again after the post (firing is latched). */
static volatile u32 power_req[4];

unsigned int FM_DevPlatform_capabilities(void) { return FM_DEV_CAN_ALL; }

int FM_DevPlatform_timerReady(void) { return *TIMER_READY == 1; }

int FM_DevPlatform_startPeriodic(uint32_t milliseconds, void (*tick)(uint32_t), uint32_t *handle)
{
    return software_timer_start(milliseconds, 1, tick, handle);
}

int FM_DevPlatform_setDebugGate(void)
{
    u32 base = cfgstore_base_ptr;
    if (base == 0)
        return -1;
    ((volatile unsigned char *)(uintptr_t)base)[CFG_DEBUG_USB] = 1;
    return 0;
}

void FM_DevPlatform_apoRead(uint8_t *live, uint8_t *source)
{
    *live = *APO_SETTING;
    *source = *APO_SOURCE;
}

void FM_DevPlatform_apoWriteOff(void)
{
    *APO_SOURCE = FM_DEV_APO_OFF_VALUE;
    *APO_SETTING = FM_DEV_APO_OFF_VALUE;
}

/* Let the coming RTC-alarm wake do a full boot (header flag 0x20). Only the RAM image is touched, with no call and no
 * lock (the timer task must not block): the stock power-off then writes the deadline, recomputes the checksum over all
 * 8 bytes and pushes them, flag included, to the power registers. The flag lives in battery-backed power registers,
 * not in the settings flash save; stock clears it on the next normal power-on, and an alarm can only boot the camera
 * while one is armed. Bit 0x20 of header byte 4 IS setting 0x3CE, "interval session active", which is why the service
 * ends that session after an alarm wake. */
static void allow_wake_boot(void) { *HDR_FLAGS = *HDR_FLAGS | HDR_WAKE_BOOT; }

void FM_DevPlatform_restartPrepare(uint32_t wake_seconds)
{
    power_req[0] = POWER_REQUEST;
    power_req[1] = 0;
    power_req[2] = RTC_SECONDS() + wake_seconds;
    power_req[3] = 0;
    allow_wake_boot();
}

int32_t FM_DevPlatform_restartPost(void)
{
    u32 hdr[3];     /* as the stock sender builds it: id 3, sender task, 2, size 0x10, payload pointer */
    hdr[0] = 3u | (dispatch_current_task() & 0xFFu) << 16 | 2u << 24;
    hdr[1] = 0x10;
    hdr[2] = (u32)(uintptr_t)power_req;
    return dispatch_send_message(2, hdr);
}

int32_t FM_DevPlatform_powerOffNow(uint32_t wake_seconds)
{
    u32 msg = *SYSCONT_PTR;
    if (msg < 0x1000u || (msg & 3u))
        return FM_DEV_ERR_MSG_PTR;
    ((volatile u32 *)(uintptr_t)msg)[2] = RTC_SECONDS() + wake_seconds;    /* the deadline the stock power-off reads at msg + 8 */
    allow_wake_boot();
    POWER_OFF();
    return FM_DEV_ERR_RETURNED;
}

int FM_DevPlatform_bootedFromAlarm(void) { return *BOOT_REASON == BOOT_REASON_ALARM; }
int FM_DevPlatform_intervalSessionActive(void) { return (*INTERVAL_BYTE & 0x20u) != 0; }

void FM_DevPlatform_endIntervalSession(void)
{
    SET_SETTING(CFG_INTERVAL_ON, 0, 0);
    SET_SETTING(CFG_INTERVAL_SHOTS, 0, 0);
}

/* Clearing the flag alone leaves mode 1, and the UI then parks in REC with a pending request and takes no picture;
 * with mode 2 it comes up in plain REC. */
void FM_DevPlatform_setPowerSwitchWakeMode(void) { SET_WAKE_MODE(2); }

uint32_t FM_DevPlatform_uiHookWord(void) { return *(volatile u32 *)UI_SITE; }

int FM_DevPlatform_inMovieMode(void) { return *INPUT_MODE == MODE_MOVIE; }

uint32_t FM_DevPlatform_convertSetting(uint32_t id, uint32_t value, uint32_t from_kind, uint32_t to_kind, int *unmapped)
{
    u32 result = uicom_map_setting_code(id, value, from_kind, to_kind);
    *unmapped = *CONVERT_BAD != 0;
    return result;
}

uint32_t FM_DevPlatform_getSetting(uint32_t id) { return setp_get(id, 0); }
void FM_DevPlatform_applySettingRow(uint32_t id, uint32_t row) { setp_apply_row(id, row); }

int FM_DevPlatform_saveSettings(void)
{
    /* !!! THIS WRITES THE CAMERA'S SETTINGS NOR, as a normal power-off does, but only when the image changed.
     * Host-requested only, UI task only, under mutex 0x29 (never from the timer: the mutex wait is infinite). */
    if (dispatch_current_task() != 0 && dispatch_wait_reserved_timed(SETTINGS_MUTEX, 0xFFFFFFFFu) == 0) {
        SAVE_IMAGE();
        LOCK_GIVE(SETTINGS_MUTEX);
        return 0;
    }
    return 1;
}

void FM_DevPlatform_barrier(void) { __asm__ volatile("dmb" ::: "memory"); }

/* Replaces the BL at INSTALL_SITE: the stock progress call first, then the install. Returns what the call returned. */
__attribute__((used, noinline)) u32 FM_DevServices_bootStep(u32 a, u32 b, u32 c, u32 d)
{
    u32 ret = STEP_CALL(a, b, c, d);
    FM_DevServices_install();
    return ret;
}
FM_HOOK_BL(INSTALL_SITE, FM_DevServices_bootStep);

/* Replaces the BL at UI_SITE: the stock step first, then the request check; returns what the step returned. */
__attribute__((used, noinline)) u32 FM_DevServices_uiHook(void)
{
    u32 r = UI_STEP();
    FM_DevServices_uiStep();
    return r;
}
FM_HOOK_BL(UI_SITE, FM_DevServices_uiHook);
