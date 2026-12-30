/* Developer mailbox logic: pure, no camera. The caller owns the mailbox and the guard state and does everything the
 * camera must do; this code only decides. See lib/dev-services for the service that calls it. */
#ifndef FM_DEV_SERVICES_LOGIC_H
#define FM_DEV_SERVICES_LOGIC_H

#include <stdint.h>

#define FM_DEV_MAGIC 0x56535644u        /* "DVSV" as bytes in memory */
#define FM_DEV_VERSION 3u
#define FM_DEV_WAKE_SECONDS 2u          /* default restart delay */
#define FM_DEV_SETTINGS_MAGIC 0x54544553u   /* "SETT": the settings requests are served */
#define FM_DEV_SAVE_REQUEST 0xFFFFFFF0u     /* req_id meaning "save the settings" */
#define FM_DEV_QUERY_VALUE 0xFFFFFFFFu      /* req_value meaning "only read the setting" */
#define FM_DEV_STAGE2_TICKS 10u         /* ticks to wait for the controller before powering off directly */
#define FM_DEV_APO_OFF_VALUE 5u         /* Auto Power Off setting value for OFF */

enum FM_DevState { FM_DEV_ST_OFF = 0, FM_DEV_ST_ARMED = 1, FM_DEV_ST_FIRING = 2, FM_DEV_ST_FAILED = 3 };
enum FM_DevError {
    FM_DEV_ERR_CFG_PTR = -1, FM_DEV_ERR_TIMER_NOT_READY = -2, FM_DEV_ERR_TIMER_START = -3,
    FM_DEV_ERR_MSG_PTR = -4, FM_DEV_ERR_RETURNED = -5, FM_DEV_ERR_DEADLINE = -6,
    FM_DEV_ERR_NO_DIRECT = -7       /* stage 2 is due, but the provider has no direct power-off */
};
/* boot_stage bits; with FM_DEV_BS_APO_OFF set, bits 8..15 hold the setting value as first seen, plus 1 */
enum FM_DevBootStage {
    FM_DEV_BS_INSTALLED = 1, FM_DEV_BS_DEBUG_USB = 2, FM_DEV_BS_TIMER = 4, FM_DEV_BS_BOOT_ARMED = 8,
    FM_DEV_BS_APO_OFF = 0x10, FM_DEV_BS_WAKE_INTERVAL_CLEARED = 0x20, FM_DEV_BS_WAKE_SEEN = 0x40,
    FM_DEV_BS_WAKE_MODE2 = 0x80
};
/* status of a settings request */
enum FM_DevSettingsStatus {
    FM_DEV_SS_OK = 0, FM_DEV_SS_ID = 1, FM_DEV_SS_UNMAPPED = 2, FM_DEV_SS_MOVIE = 3, FM_DEV_SS_DIFF = 4,
    FM_DEV_SS_LOCK = 5
};

/* The mailbox the host reads and writes with plain RAM accesses: 22 u32. The first ten are always used; the rest
 * serve the settings requests. */
struct FM_DevMailbox {
    uint32_t magic;          /* 0x00 */
    uint32_t version;        /* 0x04 */
    uint32_t state;          /* 0x08 FM_DevState; the host writes 1 to arm */
    uint32_t seconds;        /* 0x0C guard countdown in ticks */
    uint32_t wake_seconds;   /* 0x10 restart delay for the wake alarm */
    uint32_t ticks;          /* 0x14 */
    int32_t last_error;      /* 0x18 */
    uint32_t boot_stage;     /* 0x1C */
    uint32_t fire_stage;     /* 0x20 0 not fired, 1 request posted, 2 power-off called directly */
    int32_t post_rc;         /* 0x24 */
    uint32_t hook_magic;     /* 0x28 FM_DEV_SETTINGS_MAGIC when settings requests are served */
    uint32_t req_seq;        /* 0x2C the host bumps this last (1..255 wrapping, never equal to done_seq) */
    uint32_t req_id;         /* 0x30 */
    uint32_t req_value;      /* 0x34 */
    uint32_t done_seq;       /* 0x38 set to req_seq after the rest of the result is written */
    uint32_t status;         /* 0x3C FM_DevSettingsStatus */
    uint32_t old_bank;       /* 0x40 */
    uint32_t new_bank;       /* 0x44 */
    uint32_t new_input;      /* 0x48 */
    uint32_t hook_calls;     /* 0x4C */
    uint32_t site_word;      /* 0x50 the word at the UI hook site at install */
    uint32_t spare;          /* 0x54 */
};
#define FM_DEV_MAILBOX_INIT {.magic = FM_DEV_MAGIC, .version = FM_DEV_VERSION, .wake_seconds = FM_DEV_WAKE_SECONDS}
#define FM_DEV_MAILBOX_WORDS 22u

/* ---- hang guard ---- */
struct FM_DevGuard {
    uint32_t stage2_left;    /* ticks left for the controller to act on the posted request; 0 = not counting */
};

enum FM_DevGuardAction {
    FM_DEV_GUARD_NONE,       /* nothing to do */
    FM_DEV_GUARD_POST,       /* post the restart request: prepare it, call FM_devGuardPosted, then post it */
    FM_DEV_GUARD_DIRECT      /* the controller did not act: power off directly (fire_stage is already 2) */
};

/* One tick after the liveness count, the debug gate and the Auto Power Off hold. Latched: once fire_stage is
 * nonzero nothing is posted again, whatever the host writes to state. May set last_error and state FAILED. */
enum FM_DevGuardAction FM_devGuardTick(volatile struct FM_DevMailbox *m, struct FM_DevGuard *guard);
/* The request is prepared: state FIRING, fire_stage 1, start the stage-2 wait. */
void FM_devGuardPosted(volatile struct FM_DevMailbox *m, struct FM_DevGuard *guard);
/* last_error = err and state FAILED. */
void FM_devFail(volatile struct FM_DevMailbox *m, int32_t err);

/* ---- Auto Power Off hold ---- */
/* Given the live setting and the block it is copied back from, say whether both must be written FM_DEV_APO_OFF_VALUE;
 * the first time, record the value the menu had in boot_stage. */
int FM_devApoHold(volatile struct FM_DevMailbox *m, uint8_t live, uint8_t source);

/* ---- host settings requests ---- */
/* Whether the host may change this setting id. */
int FM_devSettingAllowed(uint32_t id);

#endif
