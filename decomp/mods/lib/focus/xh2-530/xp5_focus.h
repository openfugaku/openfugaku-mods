#ifndef FM_FOCUS_XP5_LOCAL_H
#define FM_FOCUS_XP5_LOCAL_H

#include <stdint.h>

enum {
    FM_FOCUS_OPT_DEFOCUS_519F = (1u << 5),
    FM_FOCUS_OPT_PAF120       = (1u << 12),
    FM_FOCUS_OPT_MOTOR_FULL   = (1u << 13),
    FM_FOCUS_OPT_EYE_GRID3X3  = (1u << 14),
    FM_FOCUS_OPT_HONEST_BOX   = (1u << 18),
    FM_FOCUS_OPT_SUBJ_BOXES   = (1u << 27),
    FM_FOCUS_OPT_FAST_CTRL    = (1u << 30),
};

#define FM_SUBJECT_BOX_MAX 8u

typedef struct {
    uint16_t x1;     /* normalized [0..10000] left */
    uint16_t y1;     /* normalized [0..10000] top */
    uint16_t x2;     /* normalized [0..10000] right */
    uint16_t y2;     /* normalized [0..10000] bottom */
    uint8_t  active; /* 1 = active AF subject (green), 0 = inactive swappable (white) */
    uint8_t  pad[3];
} FM_SubjectBox;

typedef struct {
    uint32_t ticks;  /* 100 Hz kernel tick when snapshot was captured */
    uint16_t count;  /* 0..FM_SUBJECT_BOX_MAX */
    uint16_t img_w;  /* source detector image width (aspect reference) */
    uint16_t img_h;  /* source detector image height (aspect reference) */
    uint16_t pad;
    FM_SubjectBox boxes[FM_SUBJECT_BOX_MAX];
} FM_SubjectBoxSnapshot;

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
int FM_FocusTune_currentPowerOsd(uint32_t context);
int FM_FocusTune_applyPowerOsd(uint32_t context, uint32_t mode);
int FM_FocusTune_currentSubjectAe(uint32_t context);
int FM_FocusTune_applySubjectAe(uint32_t context, uint32_t mode);
int FM_FocusTune_attachMenu(void);
void FM_FocusTune_readSubjectBoxes(FM_SubjectBoxSnapshot *out);
uint32_t FM_FocusTune_rawFlags(void);
void FM_FocusTune_setRawFlags(uint32_t flags);
uint32_t FM_FocusTune_rawRectDeadband(void);
void FM_FocusTune_setRawRectDeadband(uint32_t pixels);

void FM_PerfAe_start(void);

/* One group of RAM config block keys that a setting overrides while it is on. The owner
 * keeps the stock bytes; xp5_cfg_guard.c keeps the overrides out of a config flash save. */
typedef struct FM_CfgGuardRange {
    const uint32_t *keys;       /* one key per byte, or NULL for `count` keys from `base` */
    uint32_t base;
    uint32_t count;
    const uint8_t *stock;       /* the owner's saved stock bytes, one per key */
    const uint8_t *stock_valid; /* nonzero once `stock` holds the block's bytes */
    void (*reapply)(void);      /* write the owner's current setting to the block again */
} FM_CfgGuardRange;

void FM_CfgGuard_start(void);

/* WRAP FOCUS POINT: 0 = ENABLE (stock), 1 = DISABLE (the focus area stops at the edge of the grid). */
void FM_FocusPoint_start(void);
int FM_FocusPoint_currentWrap(uint32_t context);
int FM_FocusPoint_applyWrap(uint32_t context, uint32_t value);
int FM_CfgGuard_protect(const FM_CfgGuardRange *range);
void FM_PerfAe_onFastControlsChanged(uint32_t enabled);

void FM_BifAction_start(void);
int FM_BifAction_event(uint32_t id, uint32_t param, uint32_t ticks);
void FM_BifAction_idle(uint32_t ticks);
int FM_BifAction_currentLimiter(uint32_t context);
int FM_BifAction_applyLimiter(uint32_t context, uint32_t mode);
int32_t FM_BifAction_limiterRefPos(void);
void FM_BifAction_restoreLimiter(uint32_t mode, int32_t ref_pos);
int FM_BifAction_currentFocusSearch(uint32_t context);
int FM_BifAction_applyFocusSearch(uint32_t context, uint32_t enabled);
int FM_BifAction_currentDv720Burst(uint32_t context);
int FM_BifAction_applyDv720Burst(uint32_t context, uint32_t enabled);
int FM_BifAction_currentBifPredict(uint32_t context);
int FM_BifAction_applyBifPredict(uint32_t context, uint32_t enabled);
int FM_BifAction_predictEnabled(void);
int FM_BifAction_currentTeleCrop(uint32_t context);
int FM_BifAction_applyTeleCrop(uint32_t context, uint32_t mode);
uint32_t FM_BifAction_teleCropMode(void);
int FM_BifAction_fullCanvas(uint32_t *ox, uint32_t *oy, uint32_t *ow, uint32_t *oh);
int FM_BifAction_currentPreShotRoll(uint32_t context);
int FM_BifAction_applyPreShotRoll(uint32_t context, uint32_t mode);
int FM_BifAction_currentBirdRecall(uint32_t context);
int FM_BifAction_applyBirdRecall(uint32_t context, uint32_t mode);
int FM_BifAction_currentPortraitRecall(uint32_t context);
int FM_BifAction_applyPortraitRecall(uint32_t context, uint32_t mode);
int FM_BifAction_recallActive(void);
int FM_BifAction_settingOverride(uint32_t setting, int *value);

void FM_ShootAssist_start(void);
void FM_ShootAssist_idle(uint32_t ticks);
void FM_ShootAssist_event(uint32_t id, uint32_t ticks);
int FM_ShootAssist_currentAutoIso(uint32_t context);
int FM_ShootAssist_applyAutoIso(uint32_t context, uint32_t mode);
int FM_ShootAssist_currentIbisAutoOff(uint32_t context);
int FM_ShootAssist_applyIbisAutoOff(uint32_t context, uint32_t mode);

void FM_CineOverlay_start(void);
void FM_CineOverlay_idle(uint32_t ticks);
int FM_CineOverlay_currentWaveform(uint32_t context);
int FM_CineOverlay_applyWaveform(uint32_t context, uint32_t mode);
int FM_CineOverlay_currentFalseColor(uint32_t context);
int FM_CineOverlay_applyFalseColor(uint32_t context, uint32_t mode);
int FM_CineOverlay_currentLogZebras(uint32_t context);
int FM_CineOverlay_applyLogZebras(uint32_t context, uint32_t mode);
int FM_CineOverlay_currentFramingGuide(uint32_t context);
int FM_CineOverlay_applyFramingGuide(uint32_t context, uint32_t mode);
int FM_CineOverlay_currentShutterAngle(uint32_t context);
int FM_CineOverlay_applyShutterAngle(uint32_t context, uint32_t mode);

void FM_Persist_enableUntethered(void);
void FM_Persist_markDirty(void);
void FM_Persist_subjectModelConfirmed(void);
void FM_Persist_idle(uint32_t ticks);

void FM_PowerOsd_tryInstall(void);
void FM_PowerOsd_poll(uint32_t ticks);
void FM_PowerOsd_draw(void);
void FM_PowerOsd_reset(void);

int FM_FocusDetector_start(uint32_t ticks, const void *services);
int FM_FocusDetector_event(uint32_t id, uint32_t param, uint32_t ticks);
void FM_FocusDetector_idle(uint32_t ticks);
int FM_FocusDetector_currentMode(uint32_t context);
int FM_FocusDetector_selectFromCard(uint32_t context, uint32_t mode);

#endif
