/* OTA check and download jobs for FUJIMOD SET-UP. */
#include "../setup_internal.h"
#include "fm_stack_budget.h"

#include <stdint.h>
#include <string.h>
#include <time.h>

#include "fm_corehttp.h"
#include "fm_net_platform.h"
#include "fm_net_worker.h"
#include "fm_setup_update_platform.h"
#include "nuttx_net.h"
#include "fm_camera_restart.h"
#include "x70_ota_client.h"
#include "x70_ota_store.h"
#include "x70_ota_running_store.h"
#ifdef XPP_TARGET
#include "fm_xpp_restart.h"
#endif

#define HTTPS_RECEIVE_TIMEOUT_MS 60000u
#define HTTPS_SEND_TIMEOUT_MS 30000u
#define REQUEST_BUFFER_SIZE 2048u
#define RESPONSE_BUFFER_SIZE 8192u
#ifdef XPP_TARGET
/* coreHTTP uses half of this buffer for each ranged response body. */
#define XPP_DOWNLOAD_RESPONSE_SIZE 65536u
#define XPP_RESTART_READ_SIZE 32768u
#endif

enum setup_update_job {
    SETUP_UPDATE_NONE,
    SETUP_UPDATE_CHECK,
    SETUP_UPDATE_DOWNLOAD,
#ifdef XPP_TARGET
    SETUP_UPDATE_RESTART,
#endif
};

static volatile enum setup_update_job active_job;
static volatile unsigned int cancel_requested;
/* The client workspace is larger than the rest of the updater's storage
 * together, so a job borrows it from the netstack heap and returns it before
 * the next one.  A download therefore checks the release it installs again. */
static struct x70_ota_client_workspace *client_workspace;
static struct x70_ota_client_result client_result;
static struct x70_ota_state_workspace state_workspace;
static uint8_t request_buffer[REQUEST_BUFFER_SIZE];
static uint8_t response_buffer[RESPONSE_BUFFER_SIZE];
static char update_host[FM_SETUP_UPDATE_HOST_SIZE];
static unsigned int update_port;

static void copy_release(void)
{
    const ota_release_manifest_t *manifest = &client_workspace->release_manifest;
    struct FM_SetupState *state = FM_Setup__edit();
    unsigned int index;

    memset(&state->release, 0, sizeof state->release);
    memset(state->notes, 0, sizeof state->notes);
    state->note_count = 0;
    FM_Setup__copy_text(state->release.version, sizeof state->release.version,
              manifest->version);
    FM_Setup__copy_text(state->release.date, sizeof state->release.date, manifest->date);
    FM_Setup__copy_text(state->release.commit, sizeof state->release.commit,
              manifest->commit);
    for (index = 0; index < manifest->notes.n && index < FM_SETUP_NOTES;
         ++index) {
        FM_Setup__copy_text(state->notes[index], sizeof state->notes[index],
                  manifest->notes.items[index]);
        ++state->note_count;
    }
}

static void copy_files_from_check(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    unsigned int index;

    memset(state->files, 0, sizeof state->files);
    state->file_count = (uint8_t)client_workspace->file_count;
    for (index = 0; index < client_workspace->file_count &&
                    index < FM_SETUP_FILES; ++index) {
        const struct x70_ota_client_file *source =
            &client_workspace->files[index];
        state->files[index].size = source->size;
        state->files[index].done = source->done;
        state->files[index].present = source->present;
    }
}

/* A manifest is about 10 KiB, more than the net worker's stack can lend next
 * to the job's own frames, so one is allocated for the two reads and only the
 * facts the page shows are kept from each. Without memory the slots show
 * empty until the next job. */
static void refresh_slots(struct x70_ota_store *store)
{
    struct FM_SetupState *state = FM_Setup__edit();
    struct x70_ota_manifest *manifest;
    struct x70_ota_state boot_state;
    const struct x70_ota_last_boot *boot;
    int result[2];
    int parsed[2] = {0, 0};
    int gen[2] = {0, 0};
    unsigned int index;

    memset(state->slot, 0, sizeof state->slot);
    state->active = -1;
    memset(&boot_state, 0, sizeof boot_state);
    manifest = fm_net_platform_allocate(sizeof *manifest);
    if (!manifest)
        return;
    for (index = 0; index < 2; ++index) {
        const ota_system_manifest_t *document = &manifest->document;
        result[index] = x70_ota_manifest_read(store, (int)index, manifest);
        if (result[index] != 1 || !manifest->parsed)
            continue;
        parsed[index] = 1;
        gen[index] = manifest->gen;
        FM_Setup__copy_text(state->slot[index].version,
                  sizeof state->slot[index].version, document->version);
        FM_Setup__copy_text(state->slot[index].date,
                  sizeof state->slot[index].date, document->date);
        FM_Setup__copy_text(state->slot[index].commit,
                  sizeof state->slot[index].commit, document->commit);
    }
    fm_net_platform_release(manifest);

    if (x70_ota_state_read(store, &boot_state, &state_workspace) != 1 ||
        !boot_state.last_boot.present)
        return;
    boot = &boot_state.last_boot;
    if (boot->stage1 != X70_OTA_STAGE1_SD_CARD ||
        (boot->result != X70_OTA_BOOT_RUNNING &&
         boot->result != X70_OTA_BOOT_CONFIRMED) ||
        boot->slot < 0 || boot->slot > 1 || result[boot->slot] != 1 ||
        !parsed[boot->slot] ||
        boot->gen != gen[boot->slot])
        return;
    state->active = (int8_t)boot->slot;
}

/* The step a refused submit() stopped at. */
static enum FM_SetupFailure submit_failure;

/* Why a check or download stopped before the client ran. The values lie
 * outside the client's own statuses. */
enum {
    SETUP_UPDATE_ERROR_DNS = -100,
    SETUP_UPDATE_ERROR_CLOCK = -101,
    SETUP_UPDATE_ERROR_STORE = -102,
    SETUP_UPDATE_ERROR_NO_RELEASE = -103,
    SETUP_UPDATE_ERROR_NO_CERTIFICATES = -104,
    SETUP_UPDATE_ERROR_CERTIFICATES_ABSENT = -105,
    SETUP_UPDATE_ERROR_CERTIFICATES_DAMAGED = -106,
    SETUP_UPDATE_ERROR_CERTIFICATES_MEMORY = -107,
    SETUP_UPDATE_ERROR_CERTIFICATES_READ = -108,
    SETUP_UPDATE_ERROR_TLS = -109
};

/* What a check or download status means, in the page's words. */
static const char *client_text(int status)
{
    switch (status) {
#ifdef XPP_TARGET
    case FM_XPP_RESTART_UNAVAILABLE: return "This SD boot does not support Restart to Update.";
    case FM_XPP_RESTART_LOADER_CHANGED: return "The SD card's boot loader could not be verified.";
    case FM_XPP_RESTART_BUSY: return "The camera could not start a restart now.";
    case FM_XPP_RESTART_REJECTED: return "The camera refused the shutdown request.";
#endif
    case SETUP_UPDATE_ERROR_DNS: return "Could not set the DNS server (1.1.1.1).";
    case SETUP_UPDATE_ERROR_CLOCK: return "Could not set the clock from the internet.";
    case SETUP_UPDATE_ERROR_STORE: return "The SD card's FUJIMOD/SYSTEM folder is not available.";
    case SETUP_UPDATE_ERROR_NO_RELEASE: return "The SD card holds no FujiMod release.";
    case SETUP_UPDATE_ERROR_NO_CERTIFICATES:
        return "This FujiMod release has no certificate file (/etc/ssl/cert.pem).";
    case SETUP_UPDATE_ERROR_CERTIFICATES_ABSENT:
        return "The release's certificate file is missing from the SD card.";
    case SETUP_UPDATE_ERROR_CERTIFICATES_DAMAGED:
        return "The release's certificate file is damaged.";
    case SETUP_UPDATE_ERROR_CERTIFICATES_MEMORY:
        return "Not enough memory for the certificate file.";
    case SETUP_UPDATE_ERROR_CERTIFICATES_READ:
        return "Could not read the release's certificate file.";
    case SETUP_UPDATE_ERROR_TLS: return "Could not prepare a secure connection.";
    case X70_OTA_CLIENT_ERROR_RESOLVE: return "The update server's name did not resolve.";
    case X70_OTA_CLIENT_ERROR_NETWORK: return "Could not connect securely to the update server.";
    case X70_OTA_CLIENT_ERROR_HTTP: return "The update server refused the request.";
    case X70_OTA_CLIENT_ERROR_FORMAT:
    case X70_OTA_CLIENT_ERROR_PROTOCOL: return "The update server's reply was not understood.";
    case X70_OTA_CLIENT_ERROR_SPACE: return "Could not reserve space to stage the update.";
    case X70_OTA_CLIENT_ERROR_STORE: return "Could not read or write the update files on the SD card.";
    case X70_OTA_CLIENT_ERROR_HASH:
    case X70_OTA_CLIENT_ERROR_SIZE: return "A downloaded file was damaged.";
    case X70_OTA_CLIENT_ERROR_INCOMPLETE: return "The download stopped before it finished.";
    case X70_OTA_CLIENT_ERROR_MEMORY: return "Not enough memory for the connection.";
    default: return "The update did not start.";
    }
}

/* Why the release's certificate file could not be loaded. */
static int certificates_error(int result)
{
    switch (result) {
    case X70_OTA_ERROR_STATE: return SETUP_UPDATE_ERROR_NO_RELEASE;
    case X70_OTA_ERROR_MISSING: return SETUP_UPDATE_ERROR_NO_CERTIFICATES;
    case X70_OTA_ERROR_INCOMPLETE: return SETUP_UPDATE_ERROR_CERTIFICATES_ABSENT;
    case X70_OTA_ERROR_SIZE: return SETUP_UPDATE_ERROR_CERTIFICATES_DAMAGED;
    case X70_OTA_ERROR_SPACE: return SETUP_UPDATE_ERROR_CERTIFICATES_MEMORY;
    default: return SETUP_UPDATE_ERROR_CERTIFICATES_READ;
    }
}

static void fail(struct FM_SetupState *state, enum FM_SetupFailure failure, int status)
{
    FM_Setup__fail(&state->update_error, failure, status,
                   failure == FM_SETUP_FAILURE_BUSY ? "Another update job is running." :
                   failure == FM_SETUP_FAILURE_WORKER ? "The network task did not start." :
                   client_text(status), 0);
}

static void publish_failure(enum FM_SetupUpdate update, int status)
{
    struct FM_SetupState *state = FM_Setup__edit();
    state->update = update;
    fail(state, submit_failure, status);
    FM_Setup__changed();
}

static int client_progress(void *context,
                           const struct x70_ota_client_progress *progress)
{
    struct FM_SetupState *state;
    unsigned int index;
    (void)context;

    if (cancel_requested)
        return 1;
    if (!progress || active_job != SETUP_UPDATE_DOWNLOAD ||
        progress->phase != X70_OTA_CLIENT_PHASE_DOWNLOAD ||
        !client_workspace ||
        progress->index >= client_workspace->file_count ||
        progress->index >= FM_SETUP_FILES)
        return 0;

    index = progress->index;
    state = FM_Setup__edit();
    if (!state->files[index].present &&
        (!state->downloading_payload || state->files[index].done != progress->completed)) {
        state->downloading_payload = 1;
        state->files[index].done = progress->completed < state->files[index].size
                                    ? progress->completed : state->files[index].size;
        FM_Setup__changed();
    }
    return cancel_requested != 0;
}

static int prepare_network(void)
{
    struct fm_net_lease_dns fallback;
    fallback.dns[0] = 0;
    fallback.dns[1] = 0;
    if (fm_net_platform_dns_from_lease(&fallback) != 0)
        return SETUP_UPDATE_ERROR_DNS;
    if (nuttx_net_ntp_sync(0) != 0)
        return SETUP_UPDATE_ERROR_CLOCK;
    return 0;
}

static int run_client_on_card(enum setup_update_job job)
{
    struct x70_ota_client_config config;
    FmHttpsConfig https_config;
    FmHttpsClient *https;
    FmHttpsStatus https_status;
    struct x70_ota_store *store;
    char *pem = 0;
    uint8_t *download_buffer = 0;
    unsigned int pem_size = 0;
    int status;

    store = FM_Setup__update_store();
    if (!store)
        return SETUP_UPDATE_ERROR_STORE;
    client_workspace = fm_net_platform_allocate(sizeof *client_workspace);
    if (!client_workspace)
        return X70_OTA_CLIENT_ERROR_MEMORY;
    status = FM_Setup__read_root_bundle(&pem, &pem_size);
    if (status != 0)
        return certificates_error(status);

    memset(&https_config, 0, sizeof https_config);
    https_config.root_ca_pem = (const uint8_t *)pem;
    https_config.root_ca_pem_size = pem_size;
    https_config.request_buffer = request_buffer;
    https_config.request_buffer_size = sizeof request_buffer;
    https_config.response_buffer = response_buffer;
    https_config.response_buffer_size = sizeof response_buffer;
#ifdef XPP_TARGET
    if (job == SETUP_UPDATE_DOWNLOAD) {
        download_buffer = fm_net_platform_allocate(XPP_DOWNLOAD_RESPONSE_SIZE);
        if (download_buffer) {
            https_config.response_buffer = download_buffer;
            https_config.response_buffer_size = XPP_DOWNLOAD_RESPONSE_SIZE;
        }
    }
#endif
    https_config.receive_timeout_ms = HTTPS_RECEIVE_TIMEOUT_MS;
    https_config.send_timeout_ms = HTTPS_SEND_TIMEOUT_MS;
    https = fm_https_client_create(&https_config, &https_status);
    if (!https) {
        if (download_buffer) fm_net_platform_release(download_buffer);
        FM_Setup__free_root_bundle(pem);
        return https_status == FM_HTTPS_OUT_OF_MEMORY
                   ? X70_OTA_CLIENT_ERROR_MEMORY
                   : SETUP_UPDATE_ERROR_TLS;
    }

    memset(&config, 0, sizeof config);
    config.store = store;
    config.https = https;
    config.host = update_host;
    config.port = update_port;
    config.running_gen = FM_Release_runningGeneration();
    config.progress = client_progress;
#ifdef FM_SETUP_UPDATE_PRESERVE_STORE
    config.preserve_store = 1;
#endif

    if (job == SETUP_UPDATE_DOWNLOAD) {
        status = x70_ota_client_prepare_download(&config, client_workspace, &client_result);
        if (status == X70_OTA_CLIENT_AVAILABLE) {
            copy_release();
            copy_files_from_check();
            FM_Setup__changed();
            status = x70_ota_client_download(&config, client_workspace, &client_result);
        }
    } else {
        status = x70_ota_client_check(&config, client_workspace, &client_result);
    }
    fm_https_client_destroy(https);
    /* Sink data from this buffer may have been handed to an abandoned card
     * write: after that failure it stays allocated and unused for the boot. */
    if (download_buffer && !FM_Setup__update_store_failed())
        fm_net_platform_release(download_buffer);
    FM_Setup__free_root_bundle(pem);
    return status;
}

static int run_client(enum setup_update_job job)
{
    int status = prepare_network();
    if (status) return status;
#ifdef XPP_CARDIO_OTA_BATCH
    FM_Setup__begin_update_io();
#endif
    status = run_client_on_card(job);
#ifdef XPP_CARDIO_OTA_BATCH
    FM_Setup__end_update_io();
#endif
    return status;
}

FM_NET_WORKER_JOB(run_check);
static int run_check(void *context)
{
    struct x70_ota_store *store;
    struct FM_SetupState *state;
    time_t checked_at;
    int status;
    (void)context;

    status = run_client(SETUP_UPDATE_CHECK);
    if (status != X70_OTA_CLIENT_CANCELED) {
        checked_at = time(0);
        if (checked_at > 0 && (uint64_t)checked_at <= UINT32_MAX) {
            FM_Setup__record_update_check((uint64_t)checked_at);
            state = FM_Setup__edit();
            state->last_checked = (uint32_t)checked_at;
        }
    }

    store = FM_Setup__update_store();
    if (store)
        refresh_slots(store);
    active_job = SETUP_UPDATE_NONE;
    cancel_requested = 0;
    state = FM_Setup__edit();
    if (status == X70_OTA_CLIENT_CANCELED || cancel_requested) {
        state->update = FM_SETUP_UPDATE_IDLE;
        state->update_error = (struct FM_SetupError){0};
        FM_SetupUpdates_clearRelease(state);
    } else if (status == X70_OTA_CLIENT_AVAILABLE ||
               status == X70_OTA_CLIENT_UP_TO_DATE) {
        copy_release();
        copy_files_from_check();
        state->update = status == X70_OTA_CLIENT_AVAILABLE
                            ? FM_SETUP_UPDATE_AVAILABLE
                            : FM_SETUP_UPDATE_UP_TO_DATE;
        state->update_error = (struct FM_SetupError){0};
    } else {
        state->update = FM_SETUP_UPDATE_FAILED;
        fail(state, FM_SETUP_FAILURE_UPDATE, status);
    }
    FM_Setup__changed();
    /* The workspace chunk may be an abandoned job's buffer: park it (keep
     * the allocation, never free or reuse it) for the rest of the boot. */
    if (!FM_Setup__update_store_failed()) {
        fm_net_platform_release(client_workspace);
        client_workspace = 0;
    }
    return status;
}

FM_NET_WORKER_JOB(run_download);
static int run_download(void *context)
{
    struct x70_ota_store *store;
    struct FM_SetupState *state;
    int status;
    (void)context;

    status = run_client(SETUP_UPDATE_DOWNLOAD);
    store = FM_Setup__update_store();
    if (store)
        refresh_slots(store);
    active_job = SETUP_UPDATE_NONE;
    cancel_requested = 0;
    state = FM_Setup__edit();
    if (status == X70_OTA_CLIENT_UPDATED) {
        state->update = FM_SETUP_UPDATE_DOWNLOADED;
        state->update_error = (struct FM_SetupError){0};
    } else if (status == X70_OTA_CLIENT_CANCELED || cancel_requested) {
        state->update = FM_SETUP_UPDATE_AVAILABLE;
        state->update_error = (struct FM_SetupError){0};
    } else if (status == X70_OTA_CLIENT_UP_TO_DATE) {
        copy_release();
        copy_files_from_check();
        state->update = FM_SETUP_UPDATE_UP_TO_DATE;
        state->update_error = (struct FM_SetupError){0};
    } else {
        state->update = FM_SETUP_UPDATE_AVAILABLE;
        fail(state, FM_SETUP_FAILURE_UPDATE, status);
    }
    FM_Setup__changed();
    /* The workspace chunk may be an abandoned job's buffer: park it (keep
     * the allocation, never free or reuse it) for the rest of the boot. */
    if (!FM_Setup__update_store_failed()) {
        fm_net_platform_release(client_workspace);
        client_workspace = 0;
    }
    return status;
}

#ifdef XPP_TARGET
FM_NET_WORKER_JOB(run_restart);
static int run_restart(void *context)
{
    (void)context;
    void *scratch = fm_net_platform_allocate(XPP_RESTART_READ_SIZE);
    int status = FM_XppRestart_request(FM_Setup__update_store(),
        scratch ? scratch : response_buffer, scratch ? XPP_RESTART_READ_SIZE : sizeof response_buffer);
    if (scratch) fm_net_platform_release(scratch);
    active_job = SETUP_UPDATE_NONE;
    if (status != 0) {
        struct FM_SetupState *state = FM_Setup__edit();
        state->update = FM_SETUP_UPDATE_DOWNLOADED;
        fail(state, FM_SETUP_FAILURE_UPDATE, status);
        FM_Setup__changed();
    }
    return status;
}
#endif

static int submit(enum setup_update_job job, fm_net_worker_job worker)
{
    int status;
    int needs_endpoint = 1;
#ifdef XPP_TARGET
    needs_endpoint = job != SETUP_UPDATE_RESTART;
#endif
    submit_failure = FM_SETUP_FAILURE_BUSY;
    if (active_job != SETUP_UPDATE_NONE || fm_net_worker_busy())
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
    submit_failure = FM_SETUP_FAILURE_WORKER;
    status = fm_net_worker_start();
    if (status != 0)
        return status;

    submit_failure = FM_SETUP_FAILURE_UPDATE;
    if (needs_endpoint && FM_Setup__update_endpoint(update_host, sizeof update_host, &update_port))
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
    cancel_requested = 0;
    active_job = job;
    __sync_synchronize();
    status = fm_net_worker_submit(worker, 0);
    if (status != 0) {
        submit_failure = FM_SETUP_FAILURE_WORKER;
        active_job = SETUP_UPDATE_NONE;
        cancel_requested = 0;
        return status;
    }
    return 0;
}

int FM_SetupUpdates__check(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    int status;
    if (state->wifi != FM_SETUP_WIFI_CONNECTED)
        return X70_OTA_CLIENT_ERROR_NETWORK;

    state->update = FM_SETUP_UPDATE_CHECKING;
    state->update_error = (struct FM_SetupError){0};
    FM_SetupUpdates_clearRelease(state);
    FM_Setup__changed();

    status = submit(SETUP_UPDATE_CHECK, run_check);
    if (status != 0)
        publish_failure(FM_SETUP_UPDATE_FAILED, status);
    return status;
}

int FM_SetupUpdates__download(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    int status;
    if (state->wifi != FM_SETUP_WIFI_CONNECTED ||
        state->update != FM_SETUP_UPDATE_AVAILABLE)
        return X70_OTA_CLIENT_ERROR_ARGUMENT;

    state->update = FM_SETUP_UPDATE_DOWNLOADING;
    state->downloading_payload = 0;
    state->update_error = (struct FM_SetupError){0};
    FM_Setup__changed();
    status = submit(SETUP_UPDATE_DOWNLOAD, run_download);
    if (status != 0)
        publish_failure(FM_SETUP_UPDATE_AVAILABLE, status);
    return status;
}

int FM_SetupUpdates__cancel(void)
{
    if (active_job == SETUP_UPDATE_NONE)
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
    cancel_requested = 1;
    __sync_synchronize();
    return 0;
}

int FM_SetupUpdates__restart(void)
{
    if (FM_Setup_state()->update != FM_SETUP_UPDATE_DOWNLOADED)
        return X70_OTA_CLIENT_ERROR_ARGUMENT;
#ifdef XPP_TARGET
    struct FM_SetupState *state = FM_Setup__edit();
    state->update = FM_SETUP_UPDATE_RESTARTING;
    state->update_error = (struct FM_SetupError){0};
    int status = submit(SETUP_UPDATE_RESTART, run_restart);
    if (status)
        publish_failure(FM_SETUP_UPDATE_DOWNLOADED, status);
    else
        FM_Setup__changed();
    return status;
#else
    fm_camera_restart();
#endif
}

/* Nonzero while the update job still runs; fini waits for it to end. */
int FM_SetupUpdates__job_active(void)
{
    return active_job != SETUP_UPDATE_NONE;
}
