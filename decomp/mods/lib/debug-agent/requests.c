/* What a connected client may ask. Runs on the worker. */
#include "requests.h"

#include <string.h>

#include "files.h"
#include "fm_debug_platform.h"
#include "fm_psk_tls.h"
#include "log.h"
#include "randomness.h"

#define PAGE 0x1000ul
#define JOB_MS 5000u
#define UI_PROGRESS_TICKS (5u * FM_DEBUG_TICKS_PER_SECOND)
#define PATH_BYTES 48u /* stock refuses longer paths */
#define RESTART_LEAST 5u
#define RESTART_MOST 60u

static struct {
    uint32_t bytes; /* asked for; 0: nothing staged */
    int ready;      /* its SHA-256 was checked */
    uint8_t sha256[32];
} stage;

typedef struct Answer {
    const FM_DebugRequest *request;
    uint8_t *in, *out;
    uint32_t *size;
    uint64_t *value;
} Answer;

static const uint8_t *staged(void)
{
    return (const uint8_t *)FM_DebugPlatform_layout()->staging;
}

/* 1 when every page of the range allows it; else *value is the page that does not. */
static int range_allows(int (*allows)(uint64_t), uint64_t address, uint64_t bytes, uint64_t *value)
{
    /* By the last byte: the address after it may be past the largest number. */
    const uint64_t last = address + bytes - 1u;

    if (!bytes)
        return 1;
    if (last < address) {
        *value = address;
        return 0;
    }
    for (uint64_t page = address & ~(PAGE - 1u);; page += PAGE) {
        if (!allows(page)) {
            *value = page;
            return 0;
        }
        if (last - page < PAGE)
            return 1;
    }
}

/* One load or store per aligned word, so a counter or flag is never torn. */
static void read_memory(uint8_t *out, uint64_t from, uint32_t bytes)
{
    while (bytes) {
        uint32_t step = 1;
        if (!(from & 7u) && bytes >= 8u) {
            const uint64_t word = *(const volatile uint64_t *)from;
            memcpy(out, &word, step = sizeof(word));
        } else if (!(from & 3u) && bytes >= 4u) {
            const uint32_t word = *(const volatile uint32_t *)from;
            memcpy(out, &word, step = sizeof(word));
        } else {
            *out = *(const volatile uint8_t *)from;
        }
        out += step, from += step, bytes -= step;
    }
}

static void write_memory(uint64_t to, const uint8_t *in, uint32_t bytes)
{
    while (bytes) {
        uint32_t step = 1;
        if (!(to & 7u) && bytes >= 8u) {
            uint64_t word;
            memcpy(&word, in, step = sizeof(word));
            *(volatile uint64_t *)to = word;
        } else if (!(to & 3u) && bytes >= 4u) {
            uint32_t word;
            memcpy(&word, in, step = sizeof(word));
            *(volatile uint32_t *)to = word;
        } else {
            *(volatile uint8_t *)to = *in;
        }
        in += step, to += step, bytes -= step;
    }
}

/* The job is filled in: have the UI task run it. */
static uint32_t run_job(uint32_t milliseconds)
{
    switch (FM_DebugWorker_runJob(milliseconds)) {
    case FM_DEBUG_JOB_RAN: return FM_DEBUG_OK;
    case FM_DEBUG_JOB_CANCELED: return FM_DEBUG_BUSY;
    }
    return FM_DEBUG_UNCERTAIN;
}

static uint32_t information(const Answer *answer)
{
    const FM_DebugShared *shared = &FM_DebugShared_state;
    const FM_DebugChild *child = &FM_DebugChild_current;
    const FM_DebugLayout *layout = FM_DebugPlatform_layout();
    FM_DebugChildStatus now;
    FM_DebugInfo info;

    if (FM_DebugChild_read(&now))
        return FM_DEBUG_BUSY;
    memset(&info, 0, sizeof(info));
    info.protocol = FM_DEBUG_PROTOCOL_VERSION;
    info.bytes = sizeof(info);
    info.firmware = FM_DebugPlatform_firmware();
    info.seeded = (uint32_t)FM_DebugRandomness_added();
    memcpy(info.start_number, FM_DebugRandomness_startNumber(), sizeof(info.start_number));
    info.ticks = FM_DebugPlatform_ticks();
    info.started = FM_DebugShared_get(&shared->started);
    info.events = FM_DebugShared_get(&shared->events);
    info.idles = FM_DebugShared_get(&shared->idles);
    info.last_idle = FM_DebugShared_get(&shared->last_idle);
    info.steady_since = FM_DebugShared_get(&shared->steady_since);
    info.boot = FM_DebugShared_get(&shared->boot);
    info.boot_load = FM_DebugShared_get(&shared->boot_load);
    info.ipv4 = FM_DebugWorker_ipv4;
    info.child_state = now.state;
    info.child_source = now.source;
    info.child_slot = now.slot;
    info.child_start_result = now.start_result;
    info.child_started = now.started;
    info.child_events = FM_DebugShared_get(&child->events);
    info.child_idles = FM_DebugShared_get(&child->idles);
    info.child_file_bytes = now.file_bytes;
    info.child_crc32 = now.image_crc32;
    memcpy(info.child_sha256, now.sha256, sizeof(info.child_sha256));
    info.retired_count = FM_DebugShared_get(&child->retired_count);
    memcpy(info.retired, child->retired, info.retired_count * sizeof(info.retired[0])); /* those do not change any more */
    info.health = (uint32_t)shared->deploy.health;
    info.current = (uint32_t)shared->deploy.current;
    info.valid[0] = (uint32_t)shared->deploy.valid[0];
    info.valid[1] = (uint32_t)shared->deploy.valid[1];
    info.record = shared->deploy.record;
    info.staged_bytes = stage.bytes;
    info.staged_ready = (uint32_t)stage.ready;
    memcpy(info.payloads, layout->payloads, sizeof(info.payloads));
    info.staging = layout->staging;
    info.staging_end = layout->staging_end;
    info.agent = layout->agent;
    info.agent_end = layout->agent_end;
    memcpy(answer->out, &info, sizeof(info));
    *answer->size = sizeof(info);
    return FM_DEBUG_OK;
}

static uint32_t read_one(const Answer *answer)
{
    const FM_DebugRequest *request = answer->request;
    if (request->size || request->b > FM_DEBUG_DATA_BYTES)
        return FM_DEBUG_BAD_REQUEST;
    if (!range_allows(FM_DebugPlatform_readable, request->a, request->b, answer->value))
        return FM_DEBUG_BAD_ADDRESS;
    read_memory(answer->out, request->a, (uint32_t)request->b);
    *answer->size = (uint32_t)request->b;
    return FM_DEBUG_OK;
}

static uint32_t read_many(const Answer *answer)
{
    const uint32_t count = answer->request->size / sizeof(FM_DebugSpan);
    uint32_t total = 0;

    if (!count || answer->request->size % sizeof(FM_DebugSpan))
        return FM_DEBUG_BAD_REQUEST;
    for (uint32_t i = 0; i < count; ++i) {
        FM_DebugSpan span;
        memcpy(&span, answer->in + i * sizeof(span), sizeof(span));
        if (span.bytes > FM_DEBUG_DATA_BYTES - total)
            return FM_DEBUG_BAD_REQUEST;
        if (!range_allows(FM_DebugPlatform_readable, span.address, span.bytes, answer->value))
            return FM_DEBUG_BAD_ADDRESS;
        read_memory(answer->out + total, span.address, span.bytes);
        total += span.bytes;
    }
    *answer->size = total;
    return FM_DEBUG_OK;
}

static uint32_t write_one(const Answer *answer)
{
    const FM_DebugRequest *request = answer->request;
    const FM_DebugLayout *layout = FM_DebugPlatform_layout();
    if (!range_allows(FM_DebugPlatform_readable, request->a, request->size, answer->value) ||
        !range_allows(FM_DebugPlatform_writable, request->a, request->size, answer->value))
        return FM_DEBUG_BAD_ADDRESS;
    if (!request->size)
        return FM_DEBUG_OK;
    if (FM_DebugWorker_jobPending() && request->a < layout->staging_end &&
        request->a + request->size - 1u >= layout->staging)
        return FM_DEBUG_BUSY;
    write_memory(request->a, answer->in, request->size);
    if (request->flags & FM_DEBUG_WRITE_CODE)
        FM_DebugPlatform_syncCode(request->a, request->size);
    return FM_DEBUG_OK;
}

static uint32_t patch(const Answer *answer)
{
    static FM_DebugPatchWord words[FM_DEBUG_PATCH_WORDS];
    const uint32_t count = answer->request->size / sizeof(FM_DebugPatchWord);
    FM_DebugJob *job;
    uint32_t status;

    if (!count || count > FM_DEBUG_PATCH_WORDS || answer->request->size % sizeof(FM_DebugPatchWord))
        return FM_DEBUG_BAD_REQUEST;
    job = FM_DebugWorker_job(FM_DebugJobKind_PATCH);
    if (!job)
        return FM_DEBUG_BUSY;
    memcpy(words, answer->in, answer->request->size);
    job->words = words;
    job->word_count = count;
    status = run_job(JOB_MS);
    if (status != FM_DEBUG_OK)
        return status;
    *answer->value = job->result;
    return job->refused ? FM_DEBUG_MISMATCH : FM_DEBUG_OK;
}

static uint32_t call(const Answer *answer)
{
    FM_DebugCall wanted;
    FM_DebugJob *job;
    uint32_t status;

    if (answer->request->size != sizeof(wanted))
        return FM_DEBUG_BAD_REQUEST;
    memcpy(&wanted, answer->in, sizeof(wanted));
    if ((wanted.address & 3u) || !FM_DebugPlatform_readable(wanted.address)) {
        *answer->value = wanted.address & ~(PAGE - 1u);
        return FM_DEBUG_BAD_ADDRESS;
    }
    FM_DebugLog_address(wanted.on_ui ? "call on the UI task" : "call", wanted.address);
    if (!wanted.on_ui) {
        *answer->value = FM_DebugPlatform_call(wanted.address, wanted.arguments);
        return FM_DEBUG_OK;
    }
    job = FM_DebugWorker_job(FM_DebugJobKind_CALL);
    if (!job)
        return FM_DEBUG_BUSY;
    job->address = wanted.address;
    memcpy(job->arguments, wanted.arguments, sizeof(job->arguments));
    status = run_job(wanted.milliseconds ? wanted.milliseconds : JOB_MS);
    if (status != FM_DEBUG_OK)
        return status;
    *answer->value = job->result;
    return FM_DEBUG_OK;
}

static uint32_t shell(const Answer *answer)
{
    /* The command stays out of the log: it may hold anything. */
    if (!answer->request->size || strlen((const char *)answer->in) != answer->request->size)
        return FM_DEBUG_BAD_REQUEST;
    if (FM_DebugPlatform_shell((const char *)answer->in, (char *)answer->out, FM_DEBUG_DATA_BYTES))
        return FM_DEBUG_FAILED;
    *answer->size = (uint32_t)strlen((const char *)answer->out);
    return FM_DEBUG_OK;
}

/* Files ---------------------------------------------------------------------- */

static char upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

/* Plain drive B paths only. What starts the camera's payloads, and the
 * agent's own files, change through setup on a computer or through SAVE. */
static int path_allowed(const char *path, uint32_t bytes)
{
    static const char *const kept[] = {
        "B:\\FFAUTO.BIN", "B:\\MARBLE_INIT.BIN", FM_DEBUG_FOLDER "XH2PAY.BIN", FM_DEBUG_FOLDER "XH2WIFI.CFG",
        FM_DEBUG_FOLDER "XH2WIFI.SW",
        FM_DEBUG_FOLDER "XH2SEED0.BIN", FM_DEBUG_FOLDER "XH2SEED1.BIN", FM_DEBUG_FOLDER "XH2DBG0.BIN", FM_DEBUG_FOLDER "XH2DBG1.BIN",
        FM_DEBUG_FOLDER "XH2MODA.BIN", FM_DEBUG_FOLDER "XH2MODB.BIN",
    };
    if (bytes < 4u || bytes >= PATH_BYTES || strlen(path) != bytes || upper(path[0]) != 'B' || path[1] != ':' ||
        path[2] != '\\')
        return 0;
    for (uint32_t i = 3; i < bytes; ++i) {
        const char c = path[i];
        if (c <= ' ' || c > '~' || c == '/' || c == ':' || c == '~' || (c == '\\' && path[i - 1u] == '\\') ||
            (c == '.' && (path[i - 1u] == '.' || path[i - 1u] == '\\')))
            return 0;
    }
    if (path[bytes - 1u] == '.' || path[bytes - 1u] == '\\')
        return 0;
    for (uint32_t k = 0; k < sizeof(kept) / sizeof(kept[0]); ++k) {
        uint32_t i = 0;
        while (kept[k][i] && upper(path[i]) == kept[k][i])
            ++i;
        if (!kept[k][i] && !path[i])
            return 0;
    }
    return 1;
}

static uint32_t file_status(const Answer *answer, int status)
{
    *answer->value = (uint64_t)status;
    return status == FM_DEBUG_FILE_OK ? FM_DEBUG_OK : FM_DEBUG_FILE;
}

static uint32_t file_read(const Answer *answer)
{
    const FM_DebugRequest *request = answer->request;
    uint32_t count = 0, status;
    if (request->a > 0x7fffffffu || request->b > FM_DEBUG_DATA_BYTES)
        return FM_DEBUG_BAD_REQUEST;
    status = file_status(answer, FM_DebugPlatform_fileRead((const char *)answer->in, (uint32_t)request->a,
                                                           answer->out, (uint32_t)request->b, &count));
    if (status == FM_DEBUG_OK) {
        *answer->size = count;
        *answer->value = count;
    }
    return status;
}

static uint32_t file_request(const Answer *answer)
{
    if (!path_allowed((const char *)answer->in, answer->request->size))
        return FM_DEBUG_REFUSED;
    if (answer->request->operation == FM_DEBUG_FILE_READ)
        return file_read(answer);
    if (answer->request->operation == FM_DEBUG_FILE_DELETE)
        return file_status(answer, FM_DebugFiles_delete((const char *)answer->in));
    if (!stage.ready)
        return FM_DEBUG_REFUSED;
    return file_status(answer, FM_DebugFiles_write((const char *)answer->in, staged(), stage.bytes));
}

/* Staging and deployment ------------------------------------------------------- */

static void hash_memory(const void *data, uint32_t bytes, uint8_t digest[32])
{
    FM_PskTlsSha256 hash;
    FM_PskTlsSha256_start(&hash);
    FM_PskTlsSha256_add(&hash, data, bytes);
    FM_PskTlsSha256_finish(&hash, digest);
}

static uint32_t stage_begin(const Answer *answer)
{
    const FM_DebugLayout *layout = FM_DebugPlatform_layout();
    static int claimed; /* the pages were free when first used, and are the agent's since */

    if (FM_DebugWorker_jobPending()) /* it may still read them */
        return FM_DEBUG_BUSY;
    stage.bytes = 0;
    stage.ready = 0;
    if (!answer->request->a || answer->request->a > layout->staging_end - layout->staging)
        return FM_DEBUG_BAD_REQUEST;
    if (!claimed && !range_allows(FM_DebugPlatform_free, layout->staging, layout->staging_end - layout->staging,
                                  answer->value))
        return FM_DEBUG_BAD_ADDRESS;
    claimed = 1;
    stage.bytes = (uint32_t)answer->request->a;
    return FM_DEBUG_OK;
}

static uint32_t stage_data(const Answer *answer)
{
    const FM_DebugRequest *request = answer->request;
    if (FM_DebugWorker_jobPending())
        return FM_DEBUG_BUSY;
    if (!stage.bytes || request->a > stage.bytes || request->size > stage.bytes - request->a)
        return FM_DEBUG_BAD_REQUEST;
    stage.ready = 0;
    memcpy((uint8_t *)FM_DebugPlatform_layout()->staging + request->a, answer->in, request->size);
    return FM_DEBUG_OK;
}

static uint32_t stage_end(const Answer *answer)
{
    if (!stage.bytes || answer->request->size != sizeof(stage.sha256))
        return FM_DEBUG_BAD_REQUEST;
    hash_memory(staged(), stage.bytes, stage.sha256);
    stage.ready = memcmp(stage.sha256, answer->in, sizeof(stage.sha256)) == 0;
    return stage.ready ? FM_DEBUG_OK : FM_DEBUG_MISMATCH;
}

/* The staged data is still what the client sent, and is a payload. */
static uint32_t staged_payload(uint64_t *value)
{
    struct xh2_payload_header header;
    uint8_t digest[32];
    FM_DebugLoad load;

    if (!stage.ready || stage.bytes < sizeof(header))
        return FM_DEBUG_REFUSED;
    hash_memory(staged(), stage.bytes, digest);
    if (memcmp(digest, stage.sha256, sizeof(digest)) != 0) {
        stage.ready = 0;
        return FM_DEBUG_MISMATCH;
    }
    memcpy(&header, staged(), sizeof(header));
    load = FM_DebugChild_checkHeader(&header, stage.bytes);
    *value = (uint64_t)load;
    return load == FM_DebugLoad_OK ? FM_DEBUG_OK : FM_DEBUG_MISMATCH;
}

static uint32_t start_or_stop(const Answer *answer)
{
    const int start = answer->request->operation == FM_DEBUG_START;
    const int check = start && answer->request->a == FM_DEBUG_START_CHECK_ONLY;
    uint32_t status = start ? staged_payload(answer->value) : FM_DEBUG_OK;
    FM_DebugJob *job;

    if (status != FM_DEBUG_OK)
        return status;
    job = FM_DebugWorker_job(check   ? FM_DebugJobKind_CHECK_LIVE
                             : start ? FM_DebugJobKind_START_LIVE
                                     : FM_DebugJobKind_STOP);
    if (!job)
        return FM_DEBUG_BUSY;
    job->file.bytes = stage.bytes;
    memcpy(job->file.sha256, stage.sha256, sizeof(job->file.sha256));
    job->file.source = FM_DebugChildSource_LIVE;
    FM_DebugLog_text(check ? "live check" : start ? "live start" : "stop");
    status = run_job(JOB_MS);
    if (status != FM_DEBUG_OK)
        return status;
    *answer->value = job->result;
    if (job->refused)
        return FM_DEBUG_REFUSED;
    return job->result == FM_DebugLoad_OK ? FM_DEBUG_OK : FM_DEBUG_FAILED;
}

static uint32_t deploy_status(int status)
{
    if (status == FM_DEPLOY_OK)
        return FM_DEBUG_OK;
    return status == FM_DEPLOY_REFUSED ? FM_DEBUG_REFUSED : FM_DEBUG_UNCERTAIN;
}

/* The slot's file is exactly what the record says. Reads it through the caller's buffer. */
static int slot_holds(uint32_t slot, uint32_t bytes, const uint8_t sha256[32], uint8_t *buffer)
{
    FM_PskTlsSha256 hash;
    uint8_t digest[32];
    uint32_t at = 0, count = 0;

    FM_PskTlsSha256_start(&hash);
    do {
        if (FM_DebugPlatform_fileRead(FM_DebugAgent_slotPath((int)slot), at, buffer, FM_DEBUG_DATA_BYTES, &count) !=
            FM_DEBUG_FILE_OK)
            return 0;
        FM_PskTlsSha256_add(&hash, buffer, count);
        at += count;
    } while (count && at <= bytes);
    FM_PskTlsSha256_finish(&hash, digest);
    return at == bytes && memcmp(digest, sha256, sizeof(digest)) == 0;
}

/* `number` is 0 for no slot, else slot + 1. */
static int recorded_slot_holds(uint32_t number, uint8_t *buffer)
{
    const FM_DeployRecord *record = &FM_DebugShared_state.deploy.record;
    return !number || slot_holds(number - 1u, record->slot[number - 1u].bytes, record->slot[number - 1u].sha256, buffer);
}

static uint32_t save(const Answer *answer)
{
    FM_Deploy *deploy = &FM_DebugShared_state.deploy;
    const int slot = FM_Deploy_freeSlot(deploy);
    uint32_t status;

    if (slot < 0 || FM_DebugShared_get(&FM_DebugShared_state.boot) != FM_DebugBoot_SETTLED)
        return FM_DEBUG_REFUSED;
    status = staged_payload(answer->value);
    if (status != FM_DEBUG_OK)
        return status;
    /* This takes away the way back, so what stays has to be whole. */
    if (deploy->record.previous == (uint32_t)slot + 1u && !recorded_slot_holds(deploy->record.committed, answer->out)) {
        FM_DebugLog_text("save: the committed payload's file is damaged");
        *answer->value = FM_DEBUG_SAVE_COMMITTED_DAMAGED;
        return FM_DEBUG_REFUSED;
    }
    status = deploy_status(FM_Deploy_withdraw(deploy, slot));
    if (status != FM_DEBUG_OK)
        return status;
    if (FM_DebugFiles_write(FM_DebugAgent_slotPath(slot), staged(), stage.bytes) != FM_DEBUG_FILE_OK ||
        !slot_holds((uint32_t)slot, stage.bytes, stage.sha256, answer->out)) {
        FM_DebugLog_text("save: the file did not read back");
        return FM_DEBUG_FAILED;
    }
    status = deploy_status(FM_Deploy_offer(deploy, slot, stage.bytes, stage.sha256));
    *answer->value = deploy->record.generation;
    FM_DebugLog_value("saved trial", (int32_t)deploy->record.generation);
    return status;
}

static int authorization(const Answer *answer, FM_DebugAuthorization *given)
{
    if (answer->request->size != sizeof(*given))
        return 0;
    memcpy(given, answer->in, sizeof(*given));
    return memcmp(given->start_number, FM_DebugRandomness_startNumber(), sizeof(given->start_number)) == 0;
}

static uint32_t try_trial(const Answer *answer)
{
    FM_Deploy *deploy = &FM_DebugShared_state.deploy;
    FM_DebugAuthorization given;
    FM_DebugJob *job;
    uint32_t status;

    if (!authorization(answer, &given) || !deploy->record.trial ||
        FM_DebugShared_get(&FM_DebugShared_state.boot) != FM_DebugBoot_HOLD)
        return FM_DEBUG_REFUSED;
    job = FM_DebugWorker_job(FM_DebugJobKind_START_TRIAL);
    if (!job)
        return FM_DEBUG_BUSY;
    status = deploy_status(FM_Deploy_try(deploy, given.slot, given.generation, given.sha256));
    if (status != FM_DEBUG_OK)
        return status;
    job->file.bytes = deploy->record.slot[given.slot].bytes;
    memcpy(job->file.sha256, given.sha256, sizeof(job->file.sha256));
    job->file.source = FM_DebugChildSource_TRIAL;
    job->file.slot = given.slot;
    FM_DebugLog_value("trial starts:", (int32_t)given.generation);
    status = run_job(JOB_MS);
    if (status != FM_DEBUG_OK)
        return status;
    *answer->value = job->result;
    if (job->refused)
        return FM_DEBUG_REFUSED;
    return job->result == FM_DebugLoad_OK ? FM_DEBUG_OK : FM_DEBUG_FAILED;
}

static uint32_t confirm(const Answer *answer)
{
    FM_Deploy *deploy = &FM_DebugShared_state.deploy;
    FM_DebugAuthorization given;
    FM_DebugChildStatus child;
    uint32_t status;

    if (!authorization(answer, &given) || FM_DebugChild_read(&child) || child.source != FM_DebugChildSource_TRIAL ||
        child.state != FM_DebugChildState_RUNNING || !deploy->record.trial ||
        child.slot + 1u != deploy->record.trial || child.slot != given.slot ||
        child.file_bytes != deploy->record.slot[child.slot].bytes ||
        memcmp(child.sha256, given.sha256, sizeof(given.sha256)) != 0)
        return FM_DEBUG_REFUSED;
    if (!FM_DebugAgent_steady(UI_PROGRESS_TICKS))
        return FM_DEBUG_BUSY;
    status = deploy_status(FM_Deploy_confirm(deploy, given.slot, given.generation, given.sha256));
    FM_DebugLog_value("trial confirmed:", (int32_t)status);
    return status;
}

static uint32_t revert(const Answer *answer)
{
    FM_Deploy *deploy = &FM_DebugShared_state.deploy;
    const uint32_t boot = FM_DebugShared_get(&FM_DebugShared_state.boot);

    if (boot == FM_DebugBoot_WINDOW || boot == FM_DebugBoot_LOADING)
        return FM_DEBUG_BUSY;
    /* A trial that went away meanwhile must not turn this into a change of the committed payload,
     * nor a repeated request into its undoing. */
    if (answer->request->a != deploy->record.generation ||
        answer->request->b != (deploy->record.committed | (uint64_t)deploy->record.trial << 8))
        return FM_DEBUG_REFUSED;
    if (deploy->record.trial) {
        /* A waiting start then settles on the committed payload by itself. */
        return deploy_status(FM_Deploy_dropTrial(deploy, deploy->record.generation));
    }
    if (!recorded_slot_holds(deploy->record.previous, answer->out))
        return FM_DEBUG_MISMATCH;
    return deploy_status(FM_Deploy_revert(deploy));
}

static uint32_t journal(const Answer *answer)
{
    uint32_t from = (uint32_t)answer->request->a;
    *answer->size = FM_DebugLog_read(&from, answer->out, FM_DEBUG_DATA_BYTES);
    *answer->value = from;
    return FM_DEBUG_OK;
}

static uint32_t restart(const Answer *answer)
{
    const FM_DebugRequest *request = answer->request;
    /* Not yet seen to work on this body: only on the client's explicit word. */
    if (request->b != FM_DEBUG_RESTART_UNPROVEN)
        return FM_DEBUG_REFUSED;
    if (request->a < RESTART_LEAST || request->a > RESTART_MOST)
        return FM_DEBUG_BAD_REQUEST;
    FM_DebugLog_value("restart in seconds:", (int32_t)request->a);
    return FM_DebugPlatform_restart((uint32_t)request->a) ? FM_DEBUG_FAILED : FM_DEBUG_OK;
}

uint32_t FM_DebugRequests_answer(const FM_DebugRequest *request, uint8_t *in, uint8_t *out, uint32_t *size,
                                 uint64_t *value)
{
    const Answer answer = {request, in, out, size, value};
    switch ((enum FM_DebugOperation)request->operation) {
    case FM_DEBUG_INFO: return information(&answer);
    case FM_DEBUG_READ: return read_one(&answer);
    case FM_DEBUG_READV: return read_many(&answer);
    case FM_DEBUG_WRITE: return write_one(&answer);
    case FM_DEBUG_PATCH: return patch(&answer);
    case FM_DEBUG_CALL: return call(&answer);
    case FM_DEBUG_SHELL: return shell(&answer);
    case FM_DEBUG_FILE_READ:
    case FM_DEBUG_FILE_WRITE:
    case FM_DEBUG_FILE_DELETE: return file_request(&answer);
    case FM_DEBUG_STAGE_BEGIN: return stage_begin(&answer);
    case FM_DEBUG_STAGE_DATA: return stage_data(&answer);
    case FM_DEBUG_STAGE_END: return stage_end(&answer);
    case FM_DEBUG_START:
    case FM_DEBUG_STOP: return start_or_stop(&answer);
    case FM_DEBUG_SAVE: return save(&answer);
    case FM_DEBUG_TRY: return try_trial(&answer);
    case FM_DEBUG_CONFIRM: return confirm(&answer);
    case FM_DEBUG_REVERT: return revert(&answer);
    case FM_DEBUG_REPAIR: return deploy_status(FM_Deploy_repair(&FM_DebugShared_state.deploy, (int)request->a));
    case FM_DEBUG_LOG: return journal(&answer);
    case FM_DEBUG_SEED:
        if (request->size != 32u)
            return FM_DEBUG_BAD_REQUEST;
        return FM_DebugRandomness_add(in) ? FM_DEBUG_UNCERTAIN : FM_DEBUG_OK;
    case FM_DEBUG_RESTART: return restart(&answer);
    case FM_DEBUG_NETWORK_OFF: FM_DebugWorker_networkOff = 1; return FM_DEBUG_OK;
    }
    return FM_DEBUG_BAD_REQUEST;
}
