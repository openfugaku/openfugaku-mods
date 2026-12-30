/* X-H2 5.30 SD-Card Settings Persistence (B:\FFDB\XH2CFG.BIN).
 *
 * Saves and restores all 29 SHOOTING SETTING > FUJIMOD choices (including
 * SUBJECT MODEL = XP5 GEN 2 / CUSTOM 60HZ, FOCUS LIMITER encoder snapshot,
 * and Page 4 Cinema Overlays / Shutter Angle)
 * to a 64-byte checksummed file on the Slot-2 SD card (B:\FFDB\XH2CFG.BIN).
 *
 * Safety properties:
 *   - 0 internal flash/EEPROM writes, 0 trampoline slots.
 *   - Disabled during USB live debug (services == NULL); enabled only on
 *     untethered SD-card boot (services != NULL).
 *   - Menu confirm only sets a wait-free dirty flag (no blocking I/O on menu
 *     navigation, no LDXR/STXR exclusive loops).
 *   - All blocking SD reads/writes run on UI task 1 inside FM_FocusTune_idle(),
 *     with 64-byte cache-line alignment and FM_FocusPatch_flushData() around DMA.
 *   - Never saves while BIRD/PORTRAIT RECALL momentary hold is active.
 *   - A saved SUBJECT MODEL whose weights could not be loaded stays in the file
 *     until SUBJECT MODEL itself is confirmed in the menu.
 *   - A failed save is tried again at the next three idles.
 *   - Deleting B:\FFDB\XH2CFG.BIN (or removing the SD card) cleanly resets all
 *     settings to untethered defaults.
 */
#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef uint64_t u64;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint16_t u16;
typedef uint8_t  u8;

/* Verified xh2-530 blocking SD-card file I/O (symbols.tsv & dv720_slot0_xp5.c). */
#define STOCK_FILE_WRITE_WHOLE 0x01102914ul /* int (const char *path, const void *buf, u32 sz, void *cb, void *arg) */
#define STOCK_FILE_OPEN        0x0110299cul /* u32 (const char *path, int mode, void *cb, u32 *h) */
#define STOCK_FILE_READ        0x011029dcul /* u32 (void *buf, u32 sz, u32 h, void *cb, u32 *cnt) */
#define STOCK_FILE_CLOSE       0x01102aecul /* u32 (u32 h, void *cb) */

#define FM_PERSIST_MAGIC       0x46433248u  /* "H2CF" */
#define FM_PERSIST_VERSION     1u
#define FM_PERSIST_PATH        "B:\\FFDB\\XH2CFG.BIN"

/* Packed 64-byte on-card config record (single cache line). */
struct FM_PersistCfg {
    u32 magic;           /* +0x00: FM_PERSIST_MAGIC */
    u16 version;         /* +0x04: FM_PERSIST_VERSION */
    u16 size;            /* +0x06: sizeof(struct FM_PersistCfg) == 64 */
    u32 af_flags;        /* +0x08: snapshot of FM_afTune.flags */
    u32 rect_deadband;   /* +0x0c: reserved / future deadband */
    u8  af_preset;       /* +0x10: 0..6 */
    u8  subject_model;   /* +0x11: 0..2 */
    u8  limiter_mode;    /* +0x12: 0..4 */
    u8  focus_search;        /* +0x13: 0..1 */
    u8  dv720_burst;     /* +0x14: 0..1 */
    u8  bif_predict;     /* +0x15: 0..1 */
    u8  tele_crop;       /* +0x16: 0..2 */
    u8  preshot_roll;    /* +0x17: 0..2 */
    u8  bird_recall;     /* +0x18: 0..3 */
    u8  auto_iso_min;    /* +0x19: 0..4 (STOCK, 1/1F 4000, 1/2F, 1/3F, 1/4F) */
    u8  ibis_auto_off;   /* +0x1a: 0..3 (OFF, >1/1000, >1/2000, >1/4000) */
    u8  portrait_recall; /* +0x1b: 0..3 (OFF, AE-L, AF-ON, STICK) */
    s32 limiter_ref_pos;    /* +0x1c: s16 encoder snapshot for HERE - INF / NEAR - HERE */
    u8  waveform_mode;      /* +0x20: 0..2 (OFF, LUMA, RGB PARADE) */
    u8  false_color_mode;   /* +0x21: 0..2 (OFF, REC.709, F-LOG2) */
    u8  log_zebras_mode;    /* +0x22: 0..1 (OFF, ON) */
    u8  framing_guide_mode; /* +0x23: 0..5 (OFF, 2.39:1, 1.85:1, 16:9, 4:5, 9:16) */
    u8  shutter_angle_mode; /* +0x24: 0..6 (OFF, 180, 90, 144, 172.8, 270, 360) */
    u8  wrap_point_mode;    /* +0x25: 0..1 (WRAP FOCUS POINT ENABLE, DISABLE); 0 in files written before it existed */
    u8  reserved2_pad[2];   /* +0x26..+0x27 */
    u32 reserved2[5];       /* +0x28..+0x3b */
    u32 checksum;           /* +0x3c: FNV-1a 32-bit over bytes [0x00..0x3b] */
};

_Static_assert(sizeof(struct FM_PersistCfg) == 64u, "FM_PersistCfg must be 64 bytes");
_Static_assert(__builtin_offsetof(struct FM_PersistCfg, checksum) == 60u, "checksum offset");

struct FM_PersistState {
    u32 enabled;        /* +0x00 */
    u32 load_pending;   /* +0x04 */
    u32 dirty;          /* +0x08 */
    u32 loads_ok;       /* +0x0c */
    u32 loads_missing;  /* +0x10 */
    u32 loads_bad_crc;  /* +0x14 */
    u32 saves_ok;       /* +0x18 */
    u32 saves_err;      /* +0x1c */
    u32 last_rc;        /* +0x20 */
    u32 model_unloaded; /* +0x24: saved SUBJECT MODEL that could not be selected at load, 0 if none */
    u32 save_retries;   /* +0x28: retries left for a failed save */
};

#define FM_PERSIST_SAVE_RETRIES 3u

struct FM_PersistState FM_persist;

/* Single cache-line aligned DMA buffer for blocking SD reads & writes. */
static _Alignas(64) struct FM_PersistCfg cfgIoBuf;

static u32 fnv1a_32(const u8 *data, u32 len)
{
    u32 h = 0x811c9dc5u;
    for (u32 i = 0u; i < len; ++i) {
        h ^= (u32)data[i];
        h *= 0x01000193u;
    }
    return h;
}

static void zero_cfg(struct FM_PersistCfg *cfg)
{
    u8 *p = (u8 *)cfg;
    for (u32 i = 0u; i < (u32)sizeof(*cfg); ++i)
        p[i] = 0u;
}

static void pack_current_cfg(struct FM_PersistCfg *cfg)
{
    zero_cfg(cfg);
    cfg->magic           = FM_PERSIST_MAGIC;
    cfg->version         = FM_PERSIST_VERSION;
    cfg->size            = (u16)sizeof(*cfg);
    cfg->af_flags        = FM_FocusTune_rawFlags();
    cfg->af_preset       = (u8)FM_FocusTune_currentPreset(0u);
    /* The model is STOCK while a saved model's weights are missing; keep the saved choice. */
    u32 model = (u32)FM_FocusDetector_currentMode(0u);
    cfg->subject_model   = (u8)(model != 0u ? model : FM_persist.model_unloaded);
    cfg->limiter_mode    = (u8)FM_BifAction_currentLimiter(0u);
    cfg->focus_search        = (u8)FM_BifAction_currentFocusSearch(0u);
    cfg->dv720_burst     = (u8)FM_BifAction_currentDv720Burst(0u);
    cfg->bif_predict     = (u8)FM_BifAction_currentBifPredict(0u);
    cfg->tele_crop       = (u8)FM_BifAction_currentTeleCrop(0u);
    cfg->preshot_roll    = (u8)FM_BifAction_currentPreShotRoll(0u);
    cfg->bird_recall     = (u8)FM_BifAction_currentBirdRecall(0u);
    cfg->auto_iso_min    = (u8)FM_ShootAssist_currentAutoIso(0u);
    cfg->ibis_auto_off   = (u8)FM_ShootAssist_currentIbisAutoOff(0u);
    cfg->portrait_recall    = (u8)FM_BifAction_currentPortraitRecall(0u);
    cfg->limiter_ref_pos    = FM_BifAction_limiterRefPos();
    cfg->waveform_mode      = (u8)FM_CineOverlay_currentWaveform(0u);
    cfg->false_color_mode   = (u8)FM_CineOverlay_currentFalseColor(0u);
    cfg->log_zebras_mode    = (u8)FM_CineOverlay_currentLogZebras(0u);
    cfg->framing_guide_mode = (u8)FM_CineOverlay_currentFramingGuide(0u);
    cfg->shutter_angle_mode = (u8)FM_CineOverlay_currentShutterAngle(0u);
    cfg->wrap_point_mode    = (u8)FM_FocusPoint_currentWrap(0u);
    cfg->checksum           = fnv1a_32((const u8 *)cfg, 60u);
}

static int apply_loaded_cfg(const struct FM_PersistCfg *cfg)
{
    if (cfg->magic != FM_PERSIST_MAGIC ||
        cfg->version != FM_PERSIST_VERSION ||
        cfg->size != (u16)sizeof(*cfg))
        return 0;

    if (cfg->checksum != fnv1a_32((const u8 *)cfg, 60u))
        return 0;

    /* Strict range validation on every field before touching runtime state. */
    if (cfg->af_preset > 6u || cfg->subject_model > 2u || cfg->limiter_mode > 4u ||
        cfg->focus_search > 1u || cfg->dv720_burst > 1u || cfg->bif_predict > 1u ||
        cfg->tele_crop > 2u || cfg->preshot_roll > 2u || cfg->bird_recall > 3u ||
        cfg->auto_iso_min > 4u || cfg->ibis_auto_off > 3u || cfg->portrait_recall > 3u ||
        cfg->waveform_mode > 2u || cfg->false_color_mode > 2u || cfg->log_zebras_mode > 1u ||
        cfg->framing_guide_mode > 5u || cfg->shutter_angle_mode > 6u ||
        cfg->wrap_point_mode > 1u)
        return 0;

    const u32 f = cfg->af_flags;
    FM_FocusTune_applyPreset(0u, cfg->af_preset);
    FM_FocusTune_applyOption(FM_FOCUS_OPT_DEFOCUS_519F, (f & FM_FOCUS_OPT_DEFOCUS_519F) ? 1u : 0u);
    FM_FocusTune_applyOption(FM_FOCUS_OPT_EYE_GRID3X3, (f & FM_FOCUS_OPT_EYE_GRID3X3) ? 1u : 0u);
    FM_FocusTune_applyOption(FM_FOCUS_OPT_PAF120,      (f & FM_FOCUS_OPT_PAF120)      ? 1u : 0u);
    FM_FocusTune_applyOption(FM_FOCUS_OPT_MOTOR_FULL,  (f & FM_FOCUS_OPT_MOTOR_FULL)  ? 1u : 0u);
    FM_FocusTune_applyOption(FM_FOCUS_OPT_HONEST_BOX,  (f & FM_FOCUS_OPT_HONEST_BOX)  ? 1u : 0u);
    FM_FocusTune_applySmooth(0u, (f >> 19) & 3u);
    FM_FocusTune_applyLock(0u,   ((f >> 21) & 3u) > 2u ? 2u : ((f >> 21) & 3u));
    FM_FocusTune_applySwitch(0u, (f >> 23) & 3u);
    FM_FocusTune_applyPowerOsd(0u, ((f >> 25) & 3u) > 2u ? 2u : ((f >> 25) & 3u));
    FM_FocusTune_applyOption(FM_FOCUS_OPT_SUBJ_BOXES,  (f & FM_FOCUS_OPT_SUBJ_BOXES)  ? 1u : 0u);
    FM_FocusTune_applySubjectAe(0u, ((f >> 28) & 3u) > 2u ? 2u : ((f >> 28) & 3u));
    FM_FocusTune_applyOption(FM_FOCUS_OPT_FAST_CTRL,   (f & FM_FOCUS_OPT_FAST_CTRL)   ? 1u : 0u);

    FM_BifAction_restoreLimiter(cfg->limiter_mode, cfg->limiter_ref_pos);
    FM_BifAction_applyFocusSearch(0u, cfg->focus_search);
    FM_BifAction_applyDv720Burst(0u, cfg->dv720_burst);
    FM_BifAction_applyBifPredict(0u, cfg->bif_predict);
    FM_BifAction_applyTeleCrop(0u, cfg->tele_crop);
    FM_BifAction_applyPreShotRoll(0u, cfg->preshot_roll);
    FM_BifAction_applyBirdRecall(0u, cfg->bird_recall);
    FM_BifAction_applyPortraitRecall(0u, cfg->portrait_recall);
    FM_ShootAssist_applyAutoIso(0u, cfg->auto_iso_min);
    FM_ShootAssist_applyIbisAutoOff(0u, cfg->ibis_auto_off);
    FM_CineOverlay_applyWaveform(0u, cfg->waveform_mode);
    FM_CineOverlay_applyFalseColor(0u, cfg->false_color_mode);
    FM_CineOverlay_applyLogZebras(0u, cfg->log_zebras_mode);
    FM_CineOverlay_applyFramingGuide(0u, cfg->framing_guide_mode);
    FM_CineOverlay_applyShutterAngle(0u, cfg->shutter_angle_mode);
    FM_FocusPoint_applyWrap(0u, cfg->wrap_point_mode);

    if (cfg->subject_model != 0u &&
        !FM_FocusDetector_selectFromCard(0u, cfg->subject_model))
        FM_persist.model_unloaded = cfg->subject_model;

    return 1;
}

static void load_from_card(void)
{
    typedef u32 (*FnFileOpen)(const char *, int, void *, u32 *);
    typedef u32 (*FnFileRead)(void *, u32, u32, void *, u32 *);
    typedef u32 (*FnFileClose)(u32, void *);
    static const char path[] = FM_PERSIST_PATH;

    FnFileOpen  f_open  = (FnFileOpen)(uintptr_t)STOCK_FILE_OPEN;
    FnFileRead  f_read  = (FnFileRead)(uintptr_t)STOCK_FILE_READ;
    FnFileClose f_close = (FnFileClose)(uintptr_t)STOCK_FILE_CLOSE;

    u32 handle = 0u;
    u32 count = 0u;
    u32 rc = f_open(path, 0, 0, &handle);
    if (rc != 0u) {
        FM_persist.loads_missing++;
        FM_persist.last_rc = rc;
        return;
    }

    zero_cfg(&cfgIoBuf);
    FM_FocusPatch_flushData((u64)(uintptr_t)&cfgIoBuf, (u64)sizeof(cfgIoBuf));
    rc = f_read(&cfgIoBuf, (u32)sizeof(cfgIoBuf), handle, 0, &count);
    FM_FocusPatch_flushData((u64)(uintptr_t)&cfgIoBuf, (u64)sizeof(cfgIoBuf));
    (void)f_close(handle, 0);

    if (rc != 0u || count != (u32)sizeof(cfgIoBuf)) {
        FM_persist.loads_bad_crc++;
        FM_persist.last_rc = rc != 0u ? rc : 0xbad00001u;
        return;
    }

    if (apply_loaded_cfg(&cfgIoBuf)) {
        FM_persist.loads_ok++;
        FM_persist.last_rc = 0u;
    } else {
        FM_persist.loads_bad_crc++;
        FM_persist.last_rc = 0xbad00002u;
    }
}

static void save_to_card(void)
{
    typedef int (*FnFileWriteWhole)(const char *, const void *, u32, void *, void *);
    static const char path[] = FM_PERSIST_PATH;
    FnFileWriteWhole f_write = (FnFileWriteWhole)(uintptr_t)STOCK_FILE_WRITE_WHOLE;

    pack_current_cfg(&cfgIoBuf);
    FM_FocusPatch_flushData((u64)(uintptr_t)&cfgIoBuf, (u64)sizeof(cfgIoBuf));
    int rc = f_write(path, &cfgIoBuf, (u32)sizeof(cfgIoBuf), 0, 0);
    if (rc == 0) {
        FM_persist.saves_ok++;
        FM_persist.last_rc = 0u;
    } else {
        FM_persist.saves_err++;
        FM_persist.last_rc = (u32)rc;
        if (FM_persist.save_retries != 0u) {
            FM_persist.save_retries--;
            __atomic_store_n(&FM_persist.dirty, 1u, __ATOMIC_RELEASE);
        }
    }
}

void FM_Persist_enableUntethered(void)
{
    __atomic_store_n(&FM_persist.enabled, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_persist.load_pending, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_persist.dirty, 0u, __ATOMIC_RELEASE);
}

void FM_Persist_markDirty(void)
{
    if (!__atomic_load_n(&FM_persist.enabled, __ATOMIC_ACQUIRE))
        return;
    /* Wait-free release store (menu UI thread is sole writer). */
    FM_persist.save_retries = FM_PERSIST_SAVE_RETRIES;
    __atomic_store_n(&FM_persist.dirty, 1u, __ATOMIC_RELEASE);
}

/* SUBJECT MODEL was confirmed in the menu: what the model is now is the owner's choice. */
void FM_Persist_subjectModelConfirmed(void)
{
    FM_persist.model_unloaded = 0u;
}

void FM_Persist_idle(u32 ticks)
{
    (void)ticks;
    if (!__atomic_load_n(&FM_persist.enabled, __ATOMIC_ACQUIRE))
        return;

    if (__atomic_load_n(&FM_persist.load_pending, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&FM_persist.load_pending, 0u, __ATOMIC_RELEASE);
        load_from_card();
        /* Do not immediately re-write what we just loaded. */
        __atomic_store_n(&FM_persist.dirty, 0u, __ATOMIC_RELEASE);
        return;
    }

    if (__atomic_load_n(&FM_persist.dirty, __ATOMIC_ACQUIRE)) {
        /* Never persist temporary BIRD RECALL override state. */
        if (FM_BifAction_recallActive())
            return;
        __atomic_store_n(&FM_persist.dirty, 0u, __ATOMIC_RELEASE);
        save_to_card();
    }
}
