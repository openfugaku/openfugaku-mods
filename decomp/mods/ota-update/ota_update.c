/* One update: NETWORKS.JSN, station Wi-Fi, DNS and time, then the OTA client. */
#include "x70_ota_update.h"
#include "ota_update_platform.h"

#include <string.h>

#include "fm_corehttp.h"
#include "fm_net_platform.h"
#include "fm_net_worker.h"
#include "nuttx_net.h"
#include "x70_ota_client.h"
#include "x70_ota_store.h"
#include "x70_ota_running_store.h"
#include "x70_wifi_control.h"
#include "x70mod.h"
#include "fm_stack_budget.h"

#define WIFI_START_TIMEOUT_MS 30000u
#define WIFI_JOIN_TIMEOUT_MS 60000u
#define WIFI_STOP_TIMEOUT_MS 15000u
#define HTTPS_RECEIVE_TIMEOUT_MS 60000u
#define HTTPS_SEND_TIMEOUT_MS 30000u
#define REQUEST_BUFFER_SIZE 2048u
#define RESPONSE_BUFFER_SIZE 8192u

X70_SHARED struct x70_ota_update_progress x70_ota_update_progress;

/* The server of the running update, copied when it starts. */
static char update_host[X70_OTA_UPDATE_HOST_SIZE];
static unsigned int update_port;

static struct x70_ota_client_workspace workspace;
static struct x70_ota_client_result client_result;
static uint8_t request_buffer[REQUEST_BUFFER_SIZE];
static uint8_t response_buffer[RESPONSE_BUFFER_SIZE];

struct wifi_result {
    volatile int event;
    volatile int status;
    struct x70_wifi_lease lease;
};

static struct wifi_result wifi_result;
static void *const wifi_owner = (void *) &x70_ota_update_progress;
static int wifi_started;

static void copy_text(char *out, unsigned int capacity, const char *text)
{
    unsigned int index = 0;
    if (!out || !capacity) return;
    if (text) {
        while (text[index] && index + 1 < capacity) {
            out[index] = text[index];
            ++index;
        }
    }
    out[index] = 0;
}

static void wifi_callback(void *context, const struct x70_wifi_result *result)
{
    (void) context;
    if (!result) return;
    wifi_result.status = result->status;
    wifi_result.lease = result->lease;
    __sync_synchronize();
    wifi_result.event = result->event;
}

static int wait_wifi(int event)
{
    for (;;) {
        (void) x70_wifi_poll(x70_ota_update_now_ms());
        if (wifi_result.event) {
            if (wifi_result.event == event && wifi_result.status == 0)
                return 0;
            return X70_OTA_UPDATE_ERROR_NETWORK;
        }
        if (x70_ota_update_progress.cancel)
            return X70_OTA_CLIENT_CANCELED;
        x70_ota_update_delay();
    }
}

static int start_wifi(void)
{
    int status;
    memset(&wifi_result, 0, sizeof wifi_result);
    status = x70_wifi_start(wifi_owner, wifi_callback, 0,
                            WIFI_START_TIMEOUT_MS, x70_ota_update_now_ms());
    if (status != X70_WIFI_OK)
        return X70_OTA_UPDATE_ERROR_NETWORK;
    wifi_started = 1;
    status = wait_wifi(X70_WIFI_EVENT_STARTED);
    if (status)
        return status;
    return 0;
}

static int join_first_network(void)
{
    const struct x70_wifi_saved_network *network;
    int status;
    if (x70_wifi_networks_count() < 1)
        return X70_OTA_UPDATE_ERROR_NETWORKS;
    network = x70_wifi_networks_get(0);
    if (!network)
        return X70_OTA_UPDATE_ERROR_NETWORKS;
    memset(&wifi_result, 0, sizeof wifi_result);
    status = x70_wifi_join(wifi_owner, network->ssid, network->ssid_length,
                           network->security, network->key, network->key_length,
                           wifi_callback, 0, WIFI_JOIN_TIMEOUT_MS,
                           x70_ota_update_now_ms());
    if (status != X70_WIFI_OK)
        return X70_OTA_UPDATE_ERROR_NETWORK;
    return wait_wifi(X70_WIFI_EVENT_JOINED);
}

static void stop_wifi(void)
{
    int status;
    if (!wifi_started) return;
    wifi_started = 0;
    x70_ota_update_progress.wifi_status = x70_wifi_link_state();
    if (x70_ota_update_progress.wifi_status == X70_WIFI_LINK_IDLE)
        return;
    memset(&wifi_result, 0, sizeof wifi_result);
    status = x70_wifi_stop(wifi_owner, wifi_callback, 0,
                           WIFI_STOP_TIMEOUT_MS, x70_ota_update_now_ms());
    if (status == X70_WIFI_ERROR_BUSY) {
        /* A start or join cancelled in flight: poll it to its event
         * (completion or its own timeout), then stop below. */
        while (!wifi_result.event) {
            (void) x70_wifi_poll(x70_ota_update_now_ms());
            if (!wifi_result.event)
                x70_ota_update_delay();
        }
        if (x70_wifi_owner() != wifi_owner ||
            x70_wifi_link_state() == X70_WIFI_LINK_IDLE) {
            x70_ota_update_progress.wifi_status = x70_wifi_link_state();
            return;
        }
        memset(&wifi_result, 0, sizeof wifi_result);
        status = x70_wifi_stop(wifi_owner, wifi_callback, 0,
                               WIFI_STOP_TIMEOUT_MS, x70_ota_update_now_ms());
    }
    if (status == X70_WIFI_OK) {
        /* Drive the stop to its event even when cancelled: nobody polls
         * after this job, and an in-flight stop wedges the link. */
        while (!wifi_result.event) {
            (void) x70_wifi_poll(x70_ota_update_now_ms());
            if (!wifi_result.event)
                x70_ota_update_delay();
        }
    } else {
        (void) x70_wifi_release(wifi_owner);
    }
    x70_ota_update_progress.wifi_status = x70_wifi_link_state();
}

static int set_network_services(void)
{
    struct fm_net_lease_dns lease;
    lease.dns[0] = wifi_result.lease.dns[0];
    lease.dns[1] = wifi_result.lease.dns[1];
    if (fm_net_platform_dns_from_lease(&lease) != 0)
        return X70_OTA_UPDATE_ERROR_NETWORK;
    if (nuttx_net_ntp_sync(0) != 0)
        return X70_OTA_UPDATE_ERROR_TIME;
    return 0;
}

static int update_progress(void *context,
                           const struct x70_ota_client_progress *progress)
{
    (void) context;
    if (!progress) return 0;
    x70_ota_update_progress.phase = progress->phase;
    x70_ota_update_progress.completed = progress->completed;
    x70_ota_update_progress.total = progress->total;
    x70_ota_update_progress.index = progress->index;
    x70_ota_update_progress.count = progress->count;
    x70_ota_update_progress.removed = progress->removed;
    x70_ota_update_progress.gen = progress->gen;
    x70_ota_update_progress.slot = progress->slot;
    copy_text(x70_ota_update_progress.path, X70_OTA_UPDATE_PATH_SIZE,
              progress->path);
    __sync_synchronize();
    return x70_ota_update_progress.cancel != 0;
}

static int run_client(void)
{
    struct x70_ota_client_config config;
    FmHttpsConfig https_config;
    FmHttpsClient *https;
    FmHttpsStatus https_status;
    char *pem = 0;
    unsigned int pem_size = 0;
    int status;

    status = x70_ota_update_read_root_bundle(&pem, &pem_size);
    if (status)
        return X70_OTA_UPDATE_ERROR_STORAGE;
    x70_ota_update_progress.root_bytes = pem_size;

    memset(&https_config, 0, sizeof https_config);
    https_config.root_ca_pem = (const uint8_t *) pem;
    https_config.root_ca_pem_size = pem_size;
    https_config.request_buffer = request_buffer;
    https_config.request_buffer_size = sizeof request_buffer;
    https_config.response_buffer = response_buffer;
    https_config.response_buffer_size = sizeof response_buffer;
    https_config.receive_timeout_ms = HTTPS_RECEIVE_TIMEOUT_MS;
    https_config.send_timeout_ms = HTTPS_SEND_TIMEOUT_MS;
    https = fm_https_client_create(&https_config, &https_status);
    if (!https) {
        x70_ota_update_free_root_bundle(pem);
        return https_status == FM_HTTPS_OUT_OF_MEMORY
                   ? X70_OTA_UPDATE_ERROR_MEMORY : X70_OTA_UPDATE_ERROR_TLS;
    }

    memset(&config, 0, sizeof config);
    config.store = x70_ota_update_store();
    config.https = https;
    config.host = update_host;
    config.port = update_port;
    config.running_gen = FM_Release_runningGeneration();
    config.progress = update_progress;
    config.progress_context = 0;
#ifdef XPP_TARGET_XT20_211_H
    config.preserve_store = 1;
#endif
    status = x70_ota_client_check(&config, &workspace, &client_result);
    if (status == X70_OTA_CLIENT_AVAILABLE)
        status = x70_ota_client_download(&config, &workspace, &client_result);
    fm_https_client_destroy(https);
    x70_ota_update_free_root_bundle(pem);

    if (client_result.version[0])
        copy_text(x70_ota_update_progress.version,
                  X70_OTA_UPDATE_VERSION_SIZE, client_result.version);
    if (client_result.previous_version[0])
        copy_text(x70_ota_update_progress.previous_version,
                  X70_OTA_UPDATE_VERSION_SIZE, client_result.previous_version);
    x70_ota_update_progress.gen = client_result.gen;
    x70_ota_update_progress.slot = client_result.slot;
    return status;
}

__attribute__((weak)) void x70_ota_update_checkpoint(int step)
{
    (void) step;
}

static int run_update(void)
{
    struct x70_wifi_file file;
    int status;

    x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_NETWORKS);
    memset(&file, 0, sizeof file);
    file.read = x70_ota_update_read_file;
    status = x70_wifi_networks_load(&file);
    if (status != X70_WIFI_OK)
        return X70_OTA_UPDATE_ERROR_NETWORKS;
    if (x70_wifi_networks_count() < 1)
        return X70_OTA_UPDATE_ERROR_NETWORKS;
    if (x70_ota_update_progress.cancel)
        return X70_OTA_CLIENT_CANCELED;

    x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_WIFI_START);
    status = start_wifi();
    if (!status) {
        x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_WIFI_JOIN);
        status = join_first_network();
    }
    if (!status) {
        x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_SERVICES);
        status = set_network_services();
    }
    if (!status) {
        x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_CLIENT);
        status = run_client();
    }
    x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_WIFI_STOP);
    stop_wifi();
    return status;
}

FM_NET_WORKER_JOB(update_job);
static int update_job(void *context)
{
    int status;
    (void) context;
    x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_JOB);
    status = run_update();
    x70_ota_update_checkpoint(X70_OTA_UPDATE_STEP_DONE);
    x70_ota_update_progress.client_status = status;
    if (status == X70_OTA_CLIENT_UPDATED)
        x70_ota_update_progress.state = X70_OTA_UPDATE_UPDATED;
    else if (status == X70_OTA_CLIENT_UP_TO_DATE)
        x70_ota_update_progress.state = X70_OTA_UPDATE_UP_TO_DATE;
    else if (status == X70_OTA_CLIENT_CANCELED
             || x70_ota_update_progress.cancel)
        x70_ota_update_progress.state = X70_OTA_UPDATE_CANCELED;
    else
        x70_ota_update_progress.state = X70_OTA_UPDATE_FAILED;
    x70_ota_update_progress.status = status;
    __sync_synchronize();
    x70_ota_update_power_release();
    return 0;
}

int x70_ota_update_start(void)
{
    int status;
    if (x70_ota_update_progress.state == X70_OTA_UPDATE_RUNNING
            || fm_net_worker_busy())
        return X70_OTA_UPDATE_ERROR_STATE;
    memset(&x70_ota_update_progress, 0, sizeof x70_ota_update_progress);
    x70_ota_update_progress.state = X70_OTA_UPDATE_RUNNING;
    copy_text(update_host, sizeof update_host, x70_ota_update_host);
    update_port = x70_ota_update_port;
    __sync_synchronize();

    if (x70_ota_update_power_hold() != 0) {
        x70_ota_update_progress.state = X70_OTA_UPDATE_IDLE;
        x70_ota_update_progress.status = X70_OTA_UPDATE_ERROR_POWER;
        return X70_OTA_UPDATE_ERROR_POWER;
    }
    status = fm_net_worker_start();
    if (status == 0)
        status = fm_net_worker_submit(update_job, 0);
    if (status != 0) {
        x70_ota_update_power_release();
        x70_ota_update_progress.state = X70_OTA_UPDATE_IDLE;
        x70_ota_update_progress.status = X70_OTA_UPDATE_ERROR_WORKER;
        return X70_OTA_UPDATE_ERROR_WORKER;
    }
    return X70_OTA_UPDATE_OK;
}

int x70_ota_update_cancel(void)
{
    if (x70_ota_update_progress.state != X70_OTA_UPDATE_RUNNING)
        return X70_OTA_UPDATE_ERROR_STATE;
    x70_ota_update_progress.cancel = 1;
    __sync_synchronize();
    return X70_OTA_UPDATE_OK;
}
