/* The agent's UI-task half: which payload starts, passing the loader's calls
 * on to it, and the jobs the worker cannot do itself. Nothing here waits. */
#include "fm_debug_agent.h"

#include <string.h>

#include "agent.h"
#include "files.h"
#include "fm_debug_platform.h"
#include "log.h"
#include "switch.h"

#define CONFIG_PATH FM_DEBUG_FOLDER "XH2WIFI.CFG"
#define Q_BUTTON 0x2cu
#define POWER_KEY 0x6u
#define POWER_RING 0x2004u
#define Q_PHASE_MASK 0xfffff3ffu
#define HOLD_TICKS (90u * FM_DEBUG_TICKS_PER_SECOND)
#define WINDOW_TICKS (2u * FM_DEBUG_TICKS_PER_SECOND)
#define KEEP_AWAKE_TICKS (2u * FM_DEBUG_TICKS_PER_SECOND)
#define QUIET_TICKS (5u * FM_DEBUG_TICKS_PER_SECOND)
#define GAP_TICKS (1u * FM_DEBUG_TICKS_PER_SECOND) /* rounds come at least every 200 ms */
#define WORKER_SILENT_TICKS (30u * FM_DEBUG_TICKS_PER_SECOND)
#define WAIT_ACTIVE_MS 20
#define WAIT_REST_MS 200
#define WORKER_STACK_BYTES 0x10000u

FM_DebugShared FM_DebugShared_state;
static uint8_t worker_stack[WORKER_STACK_BYTES] __attribute__((aligned(16)));
static uint32_t boot_deadline, kept_awake;

/* What this start may run, as the SD card had it. The worker changes the records
 * later; this stays. */
static struct {
    FM_DebugChildFile committed, previous, trial;
    uint32_t proven;
} selection;

const char *FM_DebugAgent_slotPath(int slot)
{
    return slot ? FM_DEBUG_FOLDER "XH2MODB.BIN" : FM_DEBUG_FOLDER "XH2MODA.BIN";
}

static int read_state(void *context, int index, void *data, uint32_t bytes)
{
    uint8_t held[sizeof(FM_DeployRecord) + 1u]; /* one more, to notice a longer file */
    uint32_t count = 0;
    const char *path = index ? FM_DEBUG_FOLDER "XH2DBG1.BIN" : FM_DEBUG_FOLDER "XH2DBG0.BIN";
    const int status = FM_DebugPlatform_fileRead(path, 0, held, sizeof(held), &count);
    (void)context;
    if (status != FM_DEBUG_FILE_OK)
        return status;
    if (bytes != sizeof(FM_DeployRecord) || count != bytes)
        return FM_DEBUG_FILE_ERROR;
    memcpy(data, held, bytes);
    return FM_DEBUG_FILE_OK;
}

static int write_state(void *context, int index, const void *data, uint32_t bytes)
{
    (void)context;
    return FM_DebugFiles_write(index ? FM_DEBUG_FOLDER "XH2DBG1.BIN" : FM_DEBUG_FOLDER "XH2DBG0.BIN", data, bytes);
}

static const FM_DeployStore state_files = {read_state, write_state, 0};

/* The slot's file as the record has it; `number` is 0 for none, else slot + 1. */
static void select_file(FM_DebugChildFile *file, const FM_DeployRecord *record, uint32_t number, uint32_t source)
{
    memset(file, 0, sizeof(*file));
    if (!number)
        return;
    file->bytes = record->slot[number - 1u].bytes;
    memcpy(file->sha256, record->slot[number - 1u].sha256, sizeof(file->sha256));
    file->source = source;
    file->slot = number - 1u;
}

static void note_steady(uint32_t since)
{
    FM_DebugShared_set(&FM_DebugShared_state.steady_since, since);
    FM_DebugShared_set(&FM_DebugShared_state.last_idle, since);
}

static void set_boot(FM_DebugBoot boot)
{
    FM_DebugShared_set(&FM_DebugShared_state.boot, (uint32_t)boot);
}

/* The other task sees the start as settled only once it is over. */
static FM_DebugLoad start_file(const FM_DebugChildFile *file, uint32_t ticks)
{
    FM_DebugLoad load;

    /* One that starts now has not seen the power key, and would write its files. */
    if (!file->bytes || FM_DebugFiles_poweringOff()) {
        FM_DebugLog_text("no payload to start");
        set_boot(FM_DebugBoot_SETTLED);
        return FM_DebugLoad_OK;
    }
    set_boot(FM_DebugBoot_LOADING);
    load = FM_DebugChild_startFile(FM_DebugAgent_slotPath((int)file->slot), file, ticks);
    FM_DebugLog_value("payload start: load", (int32_t)load);
    FM_DebugLog_value("payload start: result", FM_DebugChild_current.now.start_result);
    FM_DebugShared_set(&FM_DebugShared_state.boot_load, (uint32_t)load);
    note_steady(FM_DebugPlatform_ticks());
    set_boot(FM_DebugBoot_SETTLED);
    return load;
}

static void start_committed(uint32_t ticks)
{
    if (selection.committed.bytes && !selection.proven) {
        FM_DebugLog_text("unproven payload: press Q to leave it out");
        boot_deadline = ticks + WINDOW_TICKS;
        set_boot(FM_DebugBoot_WINDOW);
        return;
    }
    (void)start_file(&selection.committed, ticks);
}

static void read_config(void)
{
    static char text[FM_DEBUG_CONFIG_BYTES];
    FM_DebugConfig *config = &FM_DebugShared_state.config;
    uint32_t count = 0;
    const int status = FM_DebugPlatform_fileRead(CONFIG_PATH, 0, text, sizeof(text), &count);

    FM_DebugConfig_reset(config);
    config->payload_on = status == FM_DEBUG_FILE_MISSING; /* a damaged file may have said not to */
    if (status == FM_DEBUG_FILE_OK && count < sizeof(text) && FM_DebugConfig_parse(config, text, count) == 0) {
        if (config->network_on && !config->network.passphrase[0] &&
            FM_DebugPlatform_savedPassphrase(&config->network) != 0) {
            FM_DebugLog_text("configuration: the camera has no passphrase for this network");
            config->network_on = 0;
        }
    } else {
        FM_DebugLog_value("configuration: not used, file status", status);
    }
    memset(text, 0, sizeof(text));
}

int FM_DebugAgent_start(unsigned int ticks, const struct xh2_payload_services *services)
{
    FM_DebugShared *shared = &FM_DebugShared_state;
    const FM_DeployRecord *record = &shared->deploy.record;

    FM_DebugShared_set(&shared->started, ticks);
    note_steady(ticks);
    FM_DebugLog_text("agent start");
    read_config();
    FM_DebugSwitch_load();
    FM_DebugChild_setServices(services, shared->config.network_on);
    FM_Deploy_load(&shared->deploy, &state_files);
    FM_DebugLog_value("deployment records:", (int32_t)shared->deploy.health);
    select_file(&selection.committed, record, record->committed, FM_DebugChildSource_COMMITTED);
    select_file(&selection.previous, record, record->previous, FM_DebugChildSource_PREVIOUS);
    select_file(&selection.trial, record, record->trial, FM_DebugChildSource_TRIAL);
    FM_DebugShared_set(&shared->start_generation, record->generation);
    selection.proven = record->committed && record->slot[record->committed - 1u].proven;
    if (!shared->config.payload_on) {
        FM_DebugLog_text("payloads are off in the configuration");
    } else if (record->trial && !record->tried && shared->deploy.health == FM_DeployHealth_GOOD &&
               shared->config.network_on && FM_DebugSwitch_on()) {
        FM_DebugLog_value("waiting for the computer to authorize trial", (int32_t)record->generation);
        boot_deadline = ticks + HOLD_TICKS;
        set_boot(FM_DebugBoot_HOLD);
    } else {
        FM_DebugShared_set(&shared->drop_trial, record->trial != 0);
        start_committed(ticks);
    }
    if (FM_DebugPlatform_startWorker(FM_DebugWorker_run, worker_stack, sizeof(worker_stack)) != 0)
        FM_DebugLog_text("worker did not start");
    return 0;
}

static void give_up_trial(uint32_t ticks)
{
    FM_DebugShared_set(&FM_DebugShared_state.drop_trial, 1);
    start_committed(ticks);
}

static int waits_for_q(uint32_t boot)
{
    return boot == FM_DebugBoot_HOLD || boot == FM_DebugBoot_WINDOW;
}

int FM_DebugAgent_event(unsigned int id, unsigned int parameter, unsigned int ticks)
{
    FM_DebugShared *shared = &FM_DebugShared_state;
    const uint32_t boot = FM_DebugShared_get(&shared->boot);

    FM_DebugShared_set(&shared->events, shared->events + 1u);
    if (id == POWER_KEY || id == POWER_RING)
        FM_DebugFiles_powerOff();
    FM_DebugSwitch_event(id, ticks);
    if (waits_for_q(boot) && (id & Q_PHASE_MASK) == Q_BUTTON) {
        if (id == Q_BUTTON) {
            if (boot == FM_DebugBoot_HOLD) {
                FM_DebugLog_text("Q: trial skipped");
                give_up_trial(ticks);
            } else {
                FM_DebugLog_text("Q: previous payload");
                (void)start_file(&selection.previous, ticks);
            }
        }
        return 1;
    }
    return FM_DebugChild_event(id, parameter, ticks);
}

static int patch(const FM_DebugPatchWord *words, uint32_t count, uint64_t *result)
{
    for (uint32_t i = 0; i < count; ++i) {
        *result = i;
        if ((words[i].address & 3u) || !FM_DebugPlatform_readable(words[i].address) ||
            !FM_DebugPlatform_writable(words[i].address) ||
            *(const volatile uint32_t *)words[i].address != words[i].expected)
            return 1;
    }
    for (uint32_t i = 0; i < count; ++i) {
        *(volatile uint32_t *)words[i].address = words[i].value;
        FM_DebugPlatform_syncCode(words[i].address, 4);
    }
    *result = count;
    return 0;
}

static void run_job(uint32_t ticks)
{
    FM_DebugJob *job = &FM_DebugShared_state.job;
    const uint32_t boot = FM_DebugShared_get(&FM_DebugShared_state.boot);

    if (!FM_DebugShared_take(&FM_DebugShared_state.job_state, FM_DEBUG_JOB_POSTED, FM_DEBUG_JOB_CLAIMED))
        return;
    job->refused = job->offs != FM_DebugSwitch_offs() || FM_DebugFiles_poweringOff();
    job->result = 0;
    if (job->refused) {
        FM_DebugShared_set(&FM_DebugShared_state.job_state, FM_DEBUG_JOB_DONE);
        return;
    }
    switch ((FM_DebugJobKind)job->kind) {
    case FM_DebugJobKind_CALL:
        job->result = FM_DebugPlatform_call(job->address, job->arguments);
        break;
    case FM_DebugJobKind_PATCH:
        job->refused = patch(job->words, job->word_count, &job->result);
        break;
    case FM_DebugJobKind_CHECK_LIVE: {
        struct xh2_payload_header header;
        memcpy(&header, (const void *)FM_DebugPlatform_layout()->staging, sizeof(header));
        job->result = FM_DebugChild_check(&header, job->file.bytes);
        break;
    }
    case FM_DebugJobKind_START_LIVE:
        if (boot != FM_DebugBoot_SETTLED) {
            job->refused = 1;
        } else {
            job->result = FM_DebugChild_startMemory((const uint8_t *)FM_DebugPlatform_layout()->staging, &job->file,
                                                    ticks);
            note_steady(FM_DebugPlatform_ticks());
        }
        break;
    case FM_DebugJobKind_START_TRIAL:
        /* The wait may have ended while the worker wrote the record, and only the
         * trial this start waited for may run. */
        if (boot != FM_DebugBoot_HOLD || job->file.slot != selection.trial.slot ||
            job->file.bytes != selection.trial.bytes ||
            memcmp(job->file.sha256, selection.trial.sha256, sizeof(job->file.sha256)) != 0)
            job->refused = 1;
        else
            job->result = start_file(&selection.trial, ticks);
        break;
    case FM_DebugJobKind_STOP:
        FM_DebugChild_stop();
        break;
    }
    FM_DebugShared_set(&FM_DebugShared_state.job_state, FM_DEBUG_JOB_DONE);
}

/* While a client is connected and the worker still comes round. Never while the
 * network changes or soon after. */
static void keep_awake(uint32_t ticks)
{
    FM_DebugShared *shared = &FM_DebugShared_state;

    if (!FM_DebugShared_get(&shared->client) || FM_DebugFiles_poweringOff() || (int32_t)(ticks - kept_awake - KEEP_AWAKE_TICKS) < 0 ||
        (int32_t)(ticks - FM_DebugShared_get(&shared->worker_seen) - WORKER_SILENT_TICKS) > 0 ||
        !FM_DebugShared_take(&shared->radio, FM_DEBUG_RADIO_FREE, FM_DEBUG_RADIO_KEEPING_AWAKE))
        return;
    if (!FM_DebugShared_get(&shared->radio_changed) ||
        (int32_t)(ticks - FM_DebugShared_get(&shared->radio_settled) - QUIET_TICKS) >= 0) {
        kept_awake = ticks;
        FM_DebugPlatform_keepAwake();
    }
    FM_DebugShared_set(&shared->radio, FM_DEBUG_RADIO_FREE);
}

static void finish_round(void)
{
    FM_DebugShared *shared = &FM_DebugShared_state;
    const uint32_t now = FM_DebugPlatform_ticks();

    if (now - shared->last_idle > GAP_TICKS)
        FM_DebugShared_set(&shared->steady_since, now);
    FM_DebugShared_set(&shared->last_idle, now);
    FM_DebugShared_set(&shared->idles, shared->idles + 1u);
}

int FM_DebugAgent_steady(uint32_t ticks)
{
    /* In this order: a gap seen in last_idle is already in steady_since. */
    const uint32_t last = FM_DebugShared_get(&FM_DebugShared_state.last_idle);
    const uint32_t since = FM_DebugShared_get(&FM_DebugShared_state.steady_since);
    return (int32_t)(last - since - ticks) >= 0 && (int32_t)(FM_DebugPlatform_ticks() - last - GAP_TICKS) <= 0;
}

int FM_DebugAgent_idle(unsigned int ticks)
{
    FM_DebugShared *shared = &FM_DebugShared_state;
    const FM_DebugChild *child = &FM_DebugChild_current;
    const uint32_t boot = FM_DebugShared_get(&shared->boot);
    int wait;

    /* Before any job: an authorization that comes too late starts nothing. */
    if (waits_for_q(boot) && (int32_t)(ticks - boot_deadline) >= 0) {
        if (boot == FM_DebugBoot_HOLD) {
            FM_DebugLog_text("trial was not authorized in time");
            give_up_trial(ticks);
        } else {
            (void)start_file(&selection.committed, ticks);
        }
    }
    run_job(ticks);
    FM_DebugSwitch_save(ticks);
    FM_DebugChild_idle(ticks);
    keep_awake(ticks);
    wait = FM_DebugShared_get(&shared->client) || FM_DebugShared_get(&shared->boot) != FM_DebugBoot_SETTLED
               ? WAIT_ACTIVE_MS
               : WAIT_REST_MS;
    if (child->now.state == FM_DebugChildState_RUNNING && child->header.idle && child->idle_wait > 0) {
        const int32_t remaining = (int32_t)(child->idle_due - ticks) * 10;
        if (remaining < wait)
            wait = remaining > 1 ? remaining : 1;
    }
    finish_round();
    return wait;
}
