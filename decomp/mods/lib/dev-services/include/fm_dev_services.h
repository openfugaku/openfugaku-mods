/* Developer mailbox service (README.md): the contract between the feature that turns it on and the camera.
 *
 * A host reads and writes the mailbox `devsvc_mbox` (struct FM_DevMailbox, lib/dev-services-logic) with plain RAM
 * accesses. The service installs once at boot, counts liveness ticks from a periodic timer, runs the hang guard,
 * and serves settings requests from the UI loop. The options are this library's configurable values
 * (lib.json); the selected provider calls FM_DevServices_install and
 * FM_DevServices_uiStep from the two places in the firmware that the camera needs. */
#ifndef FM_DEV_SERVICES_H
#define FM_DEV_SERVICES_H

#include <stdint.h>
#include "fm_dev_services_logic.h"

/* Which parts of the service are on. FM_DevServices_install uses the library's configurable values; the second form
 * keeps a pointer to the supplied configuration for the life of the service. */
struct FM_DevServicesConfig {
    uint8_t debugUsb;        /* set the debug-USB gate at install and on every tick */
    uint8_t apoOff;          /* hold Auto Power Off at OFF */
    uint8_t settings;        /* serve the host's settings requests from the UI loop */
    uint16_t bootSeconds;    /* arm the hang guard with this many seconds at install (0 = leave it off) */
};

/* Camera operations supplied by the selected provider. */
/* The operation groups the provider has a located route for on its body. The service calls a group's operations only
 * when its bit is set, whatever the options say; a provider without a group defines its operations only to refuse. */
enum FM_DevPlatformCapability {
    FM_DEV_CAN_APO = 1u << 0,          /* apoRead, apoWriteOff; without it Auto Power Off is not held */
    FM_DEV_CAN_DIRECT_OFF = 1u << 1,   /* powerOffNow; without it stage 2 fails with FM_DEV_ERR_NO_DIRECT */
    FM_DEV_CAN_ALARM_WAKE = 1u << 2,   /* bootedFromAlarm; without it an alarm wake is not recorded */
    FM_DEV_CAN_INTERVAL = 1u << 3,     /* the interval-session clean-up after an alarm wake */
    FM_DEV_CAN_SETTINGS = 1u << 4,     /* uiHookWord and the settings operations; without it requests are never
                                        * announced or served */
    FM_DEV_CAN_ALL = 0x1Fu
};
unsigned int FM_DevPlatform_capabilities(void);
/* The stock timer service is running. */
int FM_DevPlatform_timerReady(void);
/* Start a periodic timer of `milliseconds`; 0 on success. `handle` is kept by the caller. */
int FM_DevPlatform_startPeriodic(uint32_t milliseconds, void (*tick)(uint32_t), uint32_t *handle);
/* Set the debug-USB gate; 0 on success, nonzero when the configuration store is not there. */
int FM_DevPlatform_setDebugGate(void);
/* Read the Auto Power Off setting and the block it is copied back from; write the OFF value to both. */
void FM_DevPlatform_apoRead(uint8_t *live, uint8_t *source);
void FM_DevPlatform_apoWriteOff(void);
/* Stage 1 of the restart: prepare the request for a wake alarm `wake_seconds` from now and let the alarm boot
 * the camera; then post it to the controller task, which runs the camera's own power-off. The post returns the
 * queue's result (0 accepted). */
void FM_DevPlatform_restartPrepare(uint32_t wake_seconds);
int32_t FM_DevPlatform_restartPost(void);
/* Stage 2: the camera's own power-off straight from the timer callback. Does not return on a camera; the result
 * is FM_DEV_ERR_MSG_PTR when the message buffer is missing, FM_DEV_ERR_RETURNED when the power-off came back. */
int32_t FM_DevPlatform_powerOffNow(uint32_t wake_seconds);
/* After an alarm wake: the boot reason is an RTC alarm; the interval session flag is set. */
int FM_DevPlatform_bootedFromAlarm(void);
int FM_DevPlatform_intervalSessionActive(void);
/* End the interval session and its shot counter. Then set the wake mode to the power-switch boot. */
void FM_DevPlatform_endIntervalSession(void);
void FM_DevPlatform_setPowerSwitchWakeMode(void);
/* The word the provider's UI hook left at the UI loop site. */
uint32_t FM_DevPlatform_uiHookWord(void);
/* Settings requests run only on the UI task. */
int FM_DevPlatform_inMovieMode(void);
/* Conversion kinds are row (0), bank (1), column 1 (2) and input (3). */
uint32_t FM_DevPlatform_convertSetting(uint32_t id, uint32_t value, uint32_t from_kind, uint32_t to_kind, int *unmapped);
uint32_t FM_DevPlatform_getSetting(uint32_t id);
void FM_DevPlatform_applySettingRow(uint32_t id, uint32_t row);
/* Save the settings under the camera's settings mutex; 0 when saved, nonzero when not in a task or the mutex is
 * not taken. Writes the settings storage like a normal power-off. */
int FM_DevPlatform_saveSettings(void);
/* Order the result words before done_seq. */
void FM_DevPlatform_barrier(void);

extern volatile struct FM_DevMailbox devsvc_mbox;

/* Called by the provider, once the configuration store is loaded and the timer service is up. Runs once. */
void FM_DevServices_install(void);
void FM_DevServices_installWith(const struct FM_DevServicesConfig *config);
/* Called by the provider at the end of every UI task loop iteration. Serves a settings request when enabled. */
void FM_DevServices_uiStep(void);

#endif
