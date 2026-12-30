#include "setup_internal.h"

void FM_Setup__boot_sync(struct FM_SetupState *state) { (void)state; }

#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "fm_camera_restart.h"
#include "fm_corehttp.h"
#include "fm_net_platform.h"
#include "fm_net_worker.h"
#include "fm_nuttx_net_platform.h"
#include "../private/build_info.h"
#include "nuttx_net.h"
#include "x70_ota_client.h"
#include "x70_ota_store.h"
#include "x70_ota_running_store.h"

int FM_Release_runningGeneration(void) { return 7; }

extern void (*const FM_BootScreenOn_fill_build)(void);
extern void (*const FM_BootBackground_publish)(void);

#define state FM_Setup__edit()

const char fujimod_version[] = "1.2.3";
const char fujimod_full_version[] = "1.2.3-deadbeef";
const char fujimod_build_date[] = "1970-01-01";
const char fujimod_body[] = "X70";
const char fujimod_firmware_version[] = "1.10";
const struct FM_SetupMod fujimod_mods[] = {{"aspect-ratio", 1}, {"clarity", 0}};
const uint16_t fujimod_mod_count = 2;
const uint16_t fujimod_mods_available = 1;

static struct x70_ota_store store;
static struct x70_ota_manifest manifests[2];
static struct x70_ota_state boot_state;
struct FmHttpsClient { unsigned int marker; };
static struct FmHttpsClient https_client;
static fm_net_worker_job pending_job;
static void *pending_context;
static int worker_running;
static int worker_result;
static int check_calls;
static int prepare_calls;
static int download_calls;
static int dns_calls;
static int ntp_calls;
static int https_create_calls;
static int https_destroy_calls;
static int persisted_checks;
static int cancel_after_progress;
static int boot_from_sd = 1;
static int restart_called;
static uint64_t last_checked;
static jmp_buf restart_point;

static char root_bundle[] = "test root";
static const time_t fixed_time = 86400 * 100;

static unsigned int changed_count;
static unsigned int net_allocations, net_releases, net_allocations_live;
void FM_SetupChanged_emit(void) { ++changed_count; }

int FM_SetupUpdates__check(void);
int FM_SetupUpdates__download(void);
int FM_SetupUpdates__cancel(void);
int FM_SetupUpdates__restart(void);
void FM_SetupUpdates__refresh_clock(struct FM_SetupState *target);

void FM_Setup__refresh_clock(struct FM_SetupState *target)
{
    FM_SetupUpdates__refresh_clock(target);
}

int FM_Setup_check(void) { return FM_SetupUpdates__check(); }
int FM_Setup_download(void) { return FM_SetupUpdates__download(); }
int FM_Setup_cancel(void) { return FM_SetupUpdates__cancel(); }
int FM_Setup_restart(void) { return FM_SetupUpdates__restart(); }

time_t time(time_t *result)
{
    if (result)
        *result = fixed_time;
    return fixed_time;
}

int fm_nuttx_net_clock_cached(struct timespec *now)
{
    now->tv_sec = fixed_time;
    now->tv_nsec = 0;
    return 0;
}

int fm_net_worker_start(void) { return 0; }

int fm_net_worker_submit(fm_net_worker_job job, void *context)
{
    if (!job || fm_net_worker_busy())
        return -1;
    pending_job = job;
    pending_context = context;
    return 0;
}

int fm_net_worker_poll(void)
{
    fm_net_worker_job job = pending_job;
    void *context = pending_context;
    if (!job)
        return 0;
    pending_job = 0;
    pending_context = 0;
    worker_running = 1;
    worker_result = job(context);
    worker_running = 0;
    return 1;
}

int fm_net_worker_busy(void) { return pending_job != 0 || worker_running; }
int fm_net_worker_last_result(void) { return worker_result; }

int fm_net_platform_dns_from_lease(const struct fm_net_lease_dns *lease)
{
    assert(lease);
    assert(lease->dns[0] == 0 && lease->dns[1] == 0);
    ++dns_calls;
    return 0;
}

void *fm_net_platform_allocate(unsigned int bytes)
{
    void *memory;
    assert(bytes != 0);
    memory = calloc(1, bytes);
    if (memory) {
        ++net_allocations;
        ++net_allocations_live;
    }
    return memory;
}

void fm_net_platform_release(void *memory)
{
    assert(memory != 0);
    assert(net_allocations_live != 0);
    --net_allocations_live;
    ++net_releases;
    free(memory);
}

int nuttx_net_ntp_sync(const char *server)
{
    assert(server == 0);
    ++ntp_calls;
    return 0;
}

int FM_Setup__update_endpoint(char *host, unsigned int capacity,
                              unsigned int *port)
{
    const char endpoint[] = "updates.example";
    if (!host || capacity < sizeof endpoint || !port)
        return -1;
    memcpy(host, endpoint, sizeof endpoint);
    *port = 443;
    return 0;
}

uint64_t FM_Setup__update_last_checked(void) { return last_checked; }

void FM_Setup__record_update_check(uint64_t timestamp)
{
    last_checked = timestamp;
    ++persisted_checks;
}

struct x70_ota_store *FM_Setup__update_store(void) { return &store; }

int FM_Setup__update_store_failed(void) { return 0; }

#ifdef XPP_CARDIO_OTA_BATCH
static int batch_active;

void FM_Setup__begin_update_io(void)
{
    assert(!batch_active);
    batch_active = 1;
}

void FM_Setup__end_update_io(void)
{
    assert(batch_active);
    batch_active = 0;
}
#endif

static int root_bundle_result;

int FM_Setup__read_root_bundle(char **pem, unsigned int *size)
{
#ifdef XPP_CARDIO_OTA_BATCH
    assert(batch_active);
#endif
    if (root_bundle_result) return root_bundle_result;
    *pem = root_bundle;
    *size = sizeof root_bundle - 1u;
    return 0;
}

void FM_Setup__free_root_bundle(char *pem) { assert(pem == root_bundle); }

FmHttpsClient *fm_https_client_create(const FmHttpsConfig *config,
                                      FmHttpsStatus *status)
{
    assert(config);
    assert(config->root_ca_pem == (const uint8_t *)root_bundle);
    assert(config->root_ca_pem_size == sizeof root_bundle - 1u);
    assert(config->request_buffer_size != 0);
    assert(config->response_buffer_size != 0);
    assert(config->receive_timeout_ms == 60000u);
    assert(config->send_timeout_ms == 30000u);
    ++https_create_calls;
    *status = FM_HTTPS_OK;
    return &https_client;
}

void fm_https_client_destroy(FmHttpsClient *client)
{
    assert(client == &https_client);
    ++https_destroy_calls;
}

static int prepare_release(const struct x70_ota_client_config *config,
                            struct x70_ota_client_workspace *workspace,
                            struct x70_ota_client_result *result)
{
    struct x70_ota_client_progress progress = {
        .phase = X70_OTA_CLIENT_PHASE_CHECK,
    };
    assert(config->store == &store);
    assert(config->https == &https_client);
    assert(strcmp(config->host, "updates.example") == 0);
    assert(config->port == 443);
    assert(config->running_gen == 7);
#ifdef XPP_CARDIO_OTA_BATCH
    assert(batch_active);
#endif
    if (config->progress(config->progress_context, &progress))
        return X70_OTA_CLIENT_CANCELED;

    memset(workspace, 0, sizeof *workspace);
    memset(result, 0, sizeof *result);
    strcpy(workspace->release_manifest.version, "1.4.0");
    strcpy(workspace->release_manifest.date, "2026-11-10");
    strcpy(workspace->release_manifest.commit, "abcdef0123456789");
    workspace->release_manifest.notes.n = 2;
    strcpy(workspace->release_manifest.notes.items[0], "First note");
    strcpy(workspace->release_manifest.notes.items[1], "Second note");
    workspace->file_count = 2;
    strcpy(workspace->files[0].path, "/firmware.patch");
    workspace->files[0].size = 100;
    workspace->files[0].done = 20;
    strcpy(workspace->files[1].path, "/etc/ssl/cert.pem");
    workspace->files[1].size = 50;
    workspace->files[1].done = 50;
    workspace->files[1].present = 1;
    workspace->checked = 1;
    result->status = X70_OTA_CLIENT_AVAILABLE;
    result->file_count = workspace->file_count;
    strcpy(result->version, workspace->release_manifest.version);
    return X70_OTA_CLIENT_AVAILABLE;
}

int x70_ota_client_check(const struct x70_ota_client_config *config,
                         struct x70_ota_client_workspace *workspace,
                         struct x70_ota_client_result *result)
{
    ++check_calls;
    return prepare_release(config, workspace, result);
}

int x70_ota_client_download(const struct x70_ota_client_config *config,
                            struct x70_ota_client_workspace *workspace,
                            struct x70_ota_client_result *result)
{
    struct x70_ota_client_progress progress = {
        .phase = X70_OTA_CLIENT_PHASE_DOWNLOAD,
        .index = 0,
        .count = 2,
        .completed = 60,
        .total = 100,
    };
    ++download_calls;
    assert(config->store == &store);
    assert(workspace->checked);
    assert(!state->downloading_payload);
    if (config->progress(config->progress_context, &progress))
        return X70_OTA_CLIENT_CANCELED;
    assert(state->downloading_payload);
    if (cancel_after_progress) {
        FM_Setup_cancel();
        progress.completed = 70;
        if (config->progress(config->progress_context, &progress))
            return X70_OTA_CLIENT_CANCELED;
    }
    progress.completed = progress.total;
    if (config->progress(config->progress_context, &progress))
        return X70_OTA_CLIENT_CANCELED;
    result->status = X70_OTA_CLIENT_UPDATED;
    return X70_OTA_CLIENT_UPDATED;
}

int x70_ota_client_prepare_download(const struct x70_ota_client_config *config,
                                    struct x70_ota_client_workspace *workspace,
                                    struct x70_ota_client_result *result)
{
    ++prepare_calls;
    return prepare_release(config, workspace, result);
}

int x70_ota_manifest_read(struct x70_ota_store *input, int slot,
                          struct x70_ota_manifest *manifest)
{
    assert(input == &store);
    assert(slot == 0 || slot == 1);
    *manifest = manifests[slot];
    return 1;
}

int x70_ota_state_read(struct x70_ota_store *input, struct x70_ota_state *out,
                       struct x70_ota_state_workspace *workspace)
{
    (void)workspace;
    assert(input == &store);
    *out = boot_state;
    if (!boot_from_sd)
        out->last_boot.stage1 = X70_OTA_STAGE1_INTERNAL_FLASH;
    return 1;
}

void fm_camera_restart(void)
{
    restart_called = 1;
    longjmp(restart_point, 1);
}

static void run_job(void)
{
    assert(fm_net_worker_poll() == 1);
#ifdef XPP_CARDIO_OTA_BATCH
    assert(!batch_active);
#endif
}

static void test_build_identity(void)
{
    FM_BootScreenOn_fill_build();
    (void)FM_Setup_state();
    assert(strcmp(state->build.version, "1.2.3") == 0);
    assert(strcmp(state->build.commit, "deadbeef") == 0);
    assert(strcmp(state->build.date, "1970-01-01") == 0);
    assert(strcmp(state->body, "X70") == 0);
    assert(strcmp(state->firmware, "1.10") == 0);
    assert(state->mods == fujimod_mods);
    assert(state->mod_count == 2);
    assert(state->mods_available == 1);
    assert(state->now == (uint32_t)fixed_time);
    assert(state->build_days == 100);
}

static void test_check_and_cancel(void)
{
    state->wifi = FM_SETUP_WIFI_CONNECTED;
    assert(FM_Setup_check() == 0);
    assert(state->update == FM_SETUP_UPDATE_CHECKING);
    assert(FM_Setup_cancel() == 0);
    run_job();
    assert(state->update == FM_SETUP_UPDATE_IDLE);
    assert(last_checked == 0);

    assert(FM_Setup_check() == 0);
    run_job();
    assert(state->update == FM_SETUP_UPDATE_AVAILABLE);
    assert(state->update_error.code == 0 && !state->update_error.text[0]);
    assert(strcmp(state->release.version, "1.4.0") == 0);
    assert(strcmp(state->release.date, "2026-11-10") == 0);
    assert(strcmp(state->release.commit, "abcdef0123456789") == 0);
    assert(state->note_count == 2);
    assert(strcmp(state->notes[1], "Second note") == 0);
    assert(state->file_count == 2);
    assert(state->files[0].size == 100 && state->files[0].done == 20);
    assert(!state->files[0].present);
    assert(state->files[1].size == 50 && state->files[1].done == 50);
    assert(state->files[1].present);
    assert(state->last_checked == (uint32_t)fixed_time);
    assert(last_checked == (uint64_t)fixed_time && persisted_checks == 1);
    assert(state->slot[0].version[0] != '\0');
    assert(strcmp(state->slot[0].date, "2026-04-03") == 0);
    assert(strcmp(state->slot[0].commit, "1111111") == 0);
    assert(strcmp(state->slot[1].version, "1.3.0") == 0);
    assert(strcmp(state->slot[1].date, "2026-08-05") == 0);
    assert(strcmp(state->slot[1].commit, "2222222") == 0);
    assert(state->active == 1);
    assert(dns_calls == 2 && ntp_calls == 2);
}

/* A check that cannot load the release's certificates says which step failed. */
static void test_certificate_failures(void)
{
    static const struct { int result, code; const char *text; } cases[] = {
        {X70_OTA_ERROR_STATE, -103, "The SD card holds no FujiMod release. Error -103."},
        {X70_OTA_ERROR_MISSING, -104,
         "This FujiMod release has no certificate file (/etc/ssl/cert.pem). Error -104."},
        {X70_OTA_ERROR_INCOMPLETE, -105,
         "The release's certificate file is missing from the SD card. Error -105."},
        {X70_OTA_ERROR_SIZE, -106, "The release's certificate file is damaged. Error -106."},
        {X70_OTA_ERROR_SPACE, -107, "Not enough memory for the certificate file. Error -107."},
        {X70_OTA_ERROR_IO, -108, "Could not read the release's certificate file. Error -108."},
    };
    state->wifi = FM_SETUP_WIFI_CONNECTED;
    for (unsigned int i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        root_bundle_result = cases[i].result;
        assert(FM_Setup_check() == 0);
        run_job();
        assert(state->update == FM_SETUP_UPDATE_FAILED);
        assert(state->update_error.code == cases[i].code);
        assert(strcmp(state->update_error.text, cases[i].text) == 0);
    }
    root_bundle_result = 0;
}

static void test_download_progress_cancel_and_restart(void)
{
    assert(FM_Setup_download() == 0);
    run_job();
    assert(state->update == FM_SETUP_UPDATE_DOWNLOADED);
    assert(state->files[0].done == 100 && !state->files[0].present);
    assert(state->files[1].done == 50 && state->files[1].present);
    restart_called = 0;
    if (setjmp(restart_point) == 0) {
        (void)FM_Setup_restart();
        assert(0);
    }
    assert(restart_called);

    assert(FM_Setup_check() == 0);
    run_job();
    assert(state->update == FM_SETUP_UPDATE_AVAILABLE);
    cancel_after_progress = 1;
    assert(FM_Setup_download() == 0);
    run_job();
    cancel_after_progress = 0;
    assert(state->update == FM_SETUP_UPDATE_AVAILABLE);
    assert(state->files[0].done == 60);
    assert(!state->files[0].present);

    boot_from_sd = 0;
    assert(FM_Setup_check() == 0);
    run_job();
    assert(state->active == -1);
}

int main(void)
{
    /* Before FM_BootBackground a change only advances the revision. */
    FM_BootScreenOn_fill_build();
    assert(changed_count == 0 && state->revision == 1);
    FM_BootBackground_publish();
    memset(state, 0, sizeof *state);
    state->active = -1;
    state->wifi = FM_SETUP_WIFI_OFF;
    assert(FM_Setup_check() == X70_OTA_CLIENT_ERROR_NETWORK);

    memset(manifests, 0, sizeof manifests);
    manifests[0].parsed = 1;
    manifests[0].gen = 4;
    strcpy(manifests[0].document.version, "1.0.0");
    strcpy(manifests[0].document.date, "2026-04-03");
    strcpy(manifests[0].document.commit, "1111111");
    manifests[1].parsed = 1;
    manifests[1].gen = 5;
    strcpy(manifests[1].document.version, "1.3.0");
    strcpy(manifests[1].document.date, "2026-08-05");
    strcpy(manifests[1].document.commit, "2222222");
    boot_state.last_boot.present = 1;
    boot_state.last_boot.stage1 = X70_OTA_STAGE1_SD_CARD;
    boot_state.last_boot.result = X70_OTA_BOOT_RUNNING;
    boot_state.last_boot.slot = 1;
    boot_state.last_boot.gen = 5;

    test_build_identity();
    test_check_and_cancel();
    test_download_progress_cancel_and_restart();
    test_certificate_failures();

    assert(check_calls == 4);
    assert(prepare_calls == 2);
    assert(download_calls == 2);
    assert(net_allocations == net_releases && net_allocations_live == 0);
    assert(https_create_calls == https_destroy_calls);
    assert(changed_count > 0);
    return 0;
}
