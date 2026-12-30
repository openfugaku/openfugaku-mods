/* The resident half of the updater: FUJIMOD SET-UP's Wi-Fi and update jobs.
 * Each job acquires the updates extension on first use, remembers one job
 * while it loads, and calls through the extension's table once it is there
 * (lib/extension/DESIGN.md, "The updater as the first extension"). */
#include "fm_setup_updates.h"
#include "fm_features.h"
#include "x70mod.h"
#include "../lib/fujimod-setup/updates/include/fm_setup_update_platform.h"
#include "../lib/fujimod-setup/setup_internal.h"

#include <string.h>

/* Keep the pending copies independent of the extension's nested headers. */
#define UPDATES_SSID_MAX 32u
#define UPDATES_KEY_MAX 64u
#define UPDATES_ERROR_ARGUMENT (-1)
#define UPDATES_ERROR_BUSY (-4)

enum updates_job {
    UPDATES_JOB_NONE,
    UPDATES_JOB_SCAN,
    UPDATES_JOB_JOIN,
    UPDATES_JOB_ASK_PASSWORD,
    UPDATES_JOB_CHECK,
    UPDATES_JOB_DOWNLOAD,
    UPDATES_JOB_CANCEL,
    UPDATES_JOB_RESTART,
};

static enum updates_job pending;
static char pending_ssid[UPDATES_SSID_MAX + 1u];
static char pending_password[UPDATES_KEY_MAX + 1u];
static int pending_has_password;
static int reference_held;

static uint32_t clock_now;
static int clock_ticks;
static int clock_anchored;

extern void dispatch_get_ticks(int *ticks);

static int wifi_job(enum updates_job job)
{
    return job == UPDATES_JOB_SCAN || job == UPDATES_JOB_JOIN ||
           job == UPDATES_JOB_ASK_PASSWORD;
}

static void publish_started(enum updates_job job)
{
    struct FM_SetupState *state = FM_Setup__edit();

    switch (job) {
    case UPDATES_JOB_SCAN:
        state->wifi = FM_SETUP_WIFI_SCANNING;
        break;
    case UPDATES_JOB_JOIN:
        state->wifi = FM_SETUP_WIFI_JOINING;
        FM_Setup__copy_text(state->ssid, sizeof state->ssid, pending_ssid);
        break;
    case UPDATES_JOB_CHECK:
        state->update = FM_SETUP_UPDATE_CHECKING;
        state->update_error = (struct FM_SetupError){0};
        FM_SetupUpdates_clearRelease(FM_Setup__edit());
        break;
    case UPDATES_JOB_DOWNLOAD:
        state->update = FM_SETUP_UPDATE_DOWNLOADING;
        state->update_error = (struct FM_SetupError){0};
        break;
    default:
        return;
    }
    FM_Setup__changed();
}

/* What a failed updater load means (enum FM_ExtensionError). Resident: the
 * updater's own texts are not loaded when it fails. */
static const char *updater_text(int error)
{
    switch (error) {
    case FM_EXTENSION_ERROR_NO_PACK: return "This system version has no updater on the SD card.";
    case FM_EXTENSION_ERROR_CARD: return "Could not read the updater from the SD card.";
    case FM_EXTENSION_ERROR_PACK:
    case FM_EXTENSION_ERROR_IMAGE: return "The updater on the SD card is damaged.";
    case FM_EXTENSION_ERROR_RESIDENT: return "The updater on the SD card is for another build.";
    case FM_EXTENSION_ERROR_ABSENT: return "This build has no updater.";
    case FM_EXTENSION_ERROR_MEMORY: return "Not enough free memory to load the updater.";
    case FM_EXTENSION_ERROR_INIT: return "The updater did not start.";
    default: return "The updater did not load.";
    }
}

/* A job that failed before the extension ran it, or that the extension
 * refused to start: `failure` says which step. */
static void publish_failure(enum updates_job job, enum FM_SetupFailure failure, int error)
{
    struct FM_SetupState *state = FM_Setup__edit();
    struct FM_SetupError *reason = wifi_job(job) ? &state->wifi_error : &state->update_error;
    const char *text = failure == FM_SETUP_FAILURE_UPDATER ? updater_text(error) :
                       failure == FM_SETUP_FAILURE_KEYBOARD ? "The keyboard did not open." :
                       failure == FM_SETUP_FAILURE_SCAN ? "The network search did not start." :
                       failure == FM_SETUP_FAILURE_JOIN ? "Could not join %s." :
                       "The update did not start.";

    if (wifi_job(job))
        state->wifi = FM_SETUP_WIFI_FAILED;
    else
        state->update = FM_SETUP_UPDATE_FAILED;
    FM_Setup__fail(reason, failure, error, text,
                   pending_ssid);
    FM_Setup__changed();
}

/* The step a job's own refusal to start reports. */
static enum FM_SetupFailure start_failure(enum updates_job job)
{
    switch (job) {
    case UPDATES_JOB_SCAN: return FM_SETUP_FAILURE_SCAN;
    case UPDATES_JOB_JOIN: return FM_SETUP_FAILURE_JOIN;
    case UPDATES_JOB_ASK_PASSWORD: return FM_SETUP_FAILURE_KEYBOARD;
    default: return FM_SETUP_FAILURE_UPDATE;
    }
}

static void run_pending(const struct FM_UpdatesExtension *updates)
{
    enum updates_job job = pending;
    int status = 0;

    pending = UPDATES_JOB_NONE;
    switch (job) {
    case UPDATES_JOB_SCAN:
        status = updates->scan();
        break;
    case UPDATES_JOB_JOIN:
        status = updates->join(pending_ssid,
                               pending_has_password ? pending_password : 0);
        break;
    case UPDATES_JOB_ASK_PASSWORD:
        status = updates->askPassword(pending_ssid);
        break;
    case UPDATES_JOB_CHECK:
        status = updates->check();
        break;
    case UPDATES_JOB_DOWNLOAD:
        status = updates->download();
        break;
    case UPDATES_JOB_CANCEL:
        status = updates->cancel();
        break;
    case UPDATES_JOB_RESTART:
        status = updates->restart();
        break;
    default:
        break;
    }
    /* A job that published its own failure keeps it. */
    if (status < 0 && (wifi_job(job) ? FM_Setup_state()->wifi != FM_SETUP_WIFI_FAILED
                                      : FM_Setup_state()->update != FM_SETUP_UPDATE_FAILED))
        publish_failure(job, start_failure(job), status);
}

static int queue_job(enum updates_job job, const char *ssid,
                     const char *password)
{
    int status;

    if (pending != UPDATES_JOB_NONE)
        return wifi_job(job) ? UPDATES_ERROR_BUSY : UPDATES_ERROR_ARGUMENT;
    pending = job;
    pending_has_password = password != 0;
    pending_ssid[0] = 0;
    pending_password[0] = 0;
    if (ssid)
        FM_Setup__copy_text(pending_ssid, sizeof pending_ssid, ssid);
    if (password)
        FM_Setup__copy_text(pending_password, sizeof pending_password,
                            password);
    publish_started(job);
    if (!reference_held) {
        status = FM_Extension_acquire(FM_EXTENSION_UPDATES);
        if (status < 0) {
            pending = UPDATES_JOB_NONE;
            publish_failure(job, FM_SETUP_FAILURE_UPDATER, status);
            return status;
        }
        reference_held = 1;
    }
    return 0;
}

static void extension_changed(void)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    FM_ExtensionState state;

    if (updates) {
        if (pending != UPDATES_JOB_NONE)
            run_pending(updates);
        return;
    }
    if (!reference_held)
        return;
    state = FM_extensionState();
    if (state.status[FM_EXTENSION_UPDATES] != FM_EXTENSION_FAILED)
        return;
    if (pending != UPDATES_JOB_NONE) {
        enum updates_job failed = pending;
        pending = UPDATES_JOB_NONE;
        publish_failure(failed, FM_SETUP_FAILURE_UPDATER, state.error[FM_EXTENSION_UPDATES]);
    }
    FM_Extension_release(FM_EXTENSION_UPDATES);
    reference_held = 0;
}
FM_ON(FM_ExtensionChanged, extension_changed);

int FM_Setup_scan(void)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    if (updates)
        return updates->scan();
    return queue_job(UPDATES_JOB_SCAN, 0, 0);
}

int FM_Setup_join(const char *ssid, const char *password)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    if (!ssid || !ssid[0] || strlen(ssid) > UPDATES_SSID_MAX ||
        (password && strlen(password) > UPDATES_KEY_MAX))
        return UPDATES_ERROR_ARGUMENT;
    if (updates)
        return updates->join(ssid, password);
    return queue_job(UPDATES_JOB_JOIN, ssid, password);
}

int FM_Setup_askPassword(const char *ssid)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    if (!ssid || !ssid[0] || strlen(ssid) > UPDATES_SSID_MAX)
        return UPDATES_ERROR_ARGUMENT;
    if (updates)
        return updates->askPassword(ssid);
    return queue_job(UPDATES_JOB_ASK_PASSWORD, ssid, 0);
}

int FM_Setup_check(void)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    if (updates)
        return updates->check();
    return queue_job(UPDATES_JOB_CHECK, 0, 0);
}

int FM_Setup_download(void)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    if (updates)
        return updates->download();
    return queue_job(UPDATES_JOB_DOWNLOAD, 0, 0);
}

int FM_Setup_cancel(void)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    struct FM_SetupState *state;

    if (updates)
        return updates->cancel();
    if (pending == UPDATES_JOB_NONE)
        return UPDATES_ERROR_ARGUMENT;
    if (pending == UPDATES_JOB_CHECK || pending == UPDATES_JOB_DOWNLOAD) {
        state = FM_Setup__edit();
        state->update = pending == UPDATES_JOB_CHECK
                            ? FM_SETUP_UPDATE_IDLE
                            : FM_SETUP_UPDATE_AVAILABLE;
        state->update_error = (struct FM_SetupError){0};
        FM_SetupUpdates_clearRelease(FM_Setup__edit());
        FM_Setup__changed();
    }
    pending = UPDATES_JOB_NONE;
    return 0;
}

#ifndef XPP_TARGET_XT20_211_H
int FM_Setup_restart(void)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    if (updates)
        return updates->restart();
    return queue_job(UPDATES_JOB_RESTART, 0, 0);
}
#endif

void FM_Setup_closeUpdates(void)
{
    pending = UPDATES_JOB_NONE;
    pending_has_password = 0;
    pending_ssid[0] = 0;
    pending_password[0] = 0;
    if (!reference_held)
        return;
    FM_Extension_release(FM_EXTENSION_UPDATES);
    reference_held = 0;
}

void FM_Setup__refresh_clock(struct FM_SetupState *state)
{
    const struct FM_UpdatesExtension *updates = FM_Extension_updates();
    int ticks = 0;

    dispatch_get_ticks(&ticks);
    if (updates) {
        updates->refreshClock(state);
        clock_now = state->now;
        clock_ticks = ticks;
        clock_anchored = 1;
        return;
    }
    if (!clock_anchored) {
        clock_now = state->now;
        clock_ticks = ticks;
        clock_anchored = 1;
    }
    state->now = clock_now + (uint32_t)(ticks - clock_ticks) / 100u;
    {
        uint64_t checked = FM_Setup__update_last_checked();
        state->last_checked = checked <= UINT32_MAX ? (uint32_t)checked : 0;
    }
}

void FM_Setup__update_settings_loaded(void)
{
    FM_Setup__changed();
}

/* The page calls these through weak declarations; a build without it (the
 * emulator's runtime install) calls them as tools. */
X70_TOOL_ENTRY(FM_Setup_scan);
X70_TOOL_ENTRY(FM_Setup_join);
X70_TOOL_ENTRY(FM_Setup_askPassword);
X70_TOOL_ENTRY(FM_Setup_check);
X70_TOOL_ENTRY(FM_Setup_download);
X70_TOOL_ENTRY(FM_Setup_cancel);
#ifndef XPP_TARGET_XT20_211_H
X70_TOOL_ENTRY(FM_Setup_restart);
#endif
X70_TOOL_ENTRY(FM_Setup_closeUpdates);

FM_FEATURE("OTA UPDATE");
