/* Portable focus tuning and subject-detector runner interface. */
#ifndef FM_FOCUS_TUNE_H
#define FM_FOCUS_TUNE_H

#include <stdint.h>

/* AF-C tuning presets exposed by the focus provider. */
enum {
    FM_FOCUS_PRESET_OFF = 0,
    FM_FOCUS_PRESET_BUGFIXES,
    FM_FOCUS_PRESET_FAST60,
    FM_FOCUS_PRESET_ACTION_S4,
    FM_FOCUS_PRESET_ADAPTIVE,
    FM_FOCUS_PRESET_PORTRAIT_S5,
    FM_FOCUS_PRESET_VIDEO_SMOOTH,
    FM_FOCUS_PRESET_COUNT,
};

/* Independent AF-C feature toggle flags exposed by the focus provider. */
enum {
    FM_FOCUS_OPT_DEFOCUS_519F = (1u << 5),
    FM_FOCUS_OPT_PAF120       = (1u << 12),
    FM_FOCUS_OPT_MOTOR_FULL   = (1u << 13),
    FM_FOCUS_OPT_EYE_GRID3X3  = (1u << 14),
    FM_FOCUS_OPT_HONEST_BOX   = (1u << 18),
};

/* Focus-transition smoothing modes (independent optional menu choice). */
enum {
    FM_FOCUS_SMOOTH_OFF = 0,
    FM_FOCUS_SMOOTH_GENTLE,
    FM_FOCUS_SMOOTH_SCURVE,
    FM_FOCUS_SMOOTH_CINE_SLOW,
    FM_FOCUS_SMOOTH_COUNT,
};

/* Subject-tracking lock-on stickiness modes (independent optional menu choice). */
enum {
    FM_FOCUS_LOCK_STOCK = 0,
    FM_FOCUS_LOCK_STICKY,
    FM_FOCUS_LOCK_VERY,
    FM_FOCUS_LOCK_COUNT,
};

/* Live-view multi-subject button-cycling modes (independent optional menu choice). */
enum {
    FM_FOCUS_SWITCH_OFF = 0,
    FM_FOCUS_SWITCH_STICK_PUSH,
    FM_FOCUS_SWITCH_STICK_LR,
    FM_FOCUS_SWITCH_AEL,
    FM_FOCUS_SWITCH_COUNT,
};

int FM_FocusTune_start(uint32_t ticks, const void *services);
int FM_FocusTune_event(uint32_t id, uint32_t param, uint32_t ticks);
int FM_FocusTune_idle(uint32_t ticks);
int FM_FocusTune_currentPreset(uint32_t context);
int FM_FocusTune_applyPreset(uint32_t context, uint32_t preset);
int FM_FocusTune_currentOption(uint32_t bit);
int FM_FocusTune_applyOption(uint32_t bit, uint32_t enabled);
int FM_FocusTune_currentSmooth(uint32_t context);
int FM_FocusTune_applySmooth(uint32_t context, uint32_t mode);
int FM_FocusTune_currentLock(uint32_t context);
int FM_FocusTune_applyLock(uint32_t context, uint32_t mode);
int FM_FocusTune_currentSwitch(uint32_t context);
int FM_FocusTune_applySwitch(uint32_t context, uint32_t mode);
int FM_FocusTune_attachMenu(void);

int FM_FocusDetector_start(uint32_t ticks, const void *services);
int FM_FocusDetector_event(uint32_t id, uint32_t param, uint32_t ticks);
void FM_FocusDetector_idle(uint32_t ticks);

#endif
