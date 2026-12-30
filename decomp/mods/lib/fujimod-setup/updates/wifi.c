/* Wi-Fi jobs for FUJIMOD SET-UP. The net worker owns wifi-control and
 * dispatches its completions; the UI only observes FM_SetupChanged. */
#include "../setup_internal.h"

#include <string.h>

#include "fm_net_worker.h"
#include "x70mod.h"
#include "x70_lifetime.h"
#include "fm_text_entry.h"
#include "x70_wifi_card.h"
#include "x70_wifi_control.h"
#include "fm_stack_budget.h"

#define WIFI_START_TIMEOUT_MS 30000u
#define WIFI_SCAN_TIMEOUT_MS 30000u
#define WIFI_JOIN_TIMEOUT_MS 60000u
#define WIFI_STOP_TIMEOUT_MS 15000u

enum wifi_job { WIFI_JOB_NONE, WIFI_JOB_SCAN, WIFI_JOB_JOIN };

#ifndef XPP_TARGET
static struct x70_task wait_task;
#endif
static X70_SHARED_READ struct x70_wifi_networks_card networks_card;
static void *const wifi_owner = (void *)&networks_card;
static enum wifi_job active_job;
static char join_ssid[X70_WIFI_SSID_MAX + 1];
static char join_password[X70_WIFI_KEY_MAX + 1];
static int join_has_password;
/* The join in flight is a typed password for a network not saved; a failure
 * then asks for the password again. */
static int join_typed;
/* The join failed and Wi-Fi restarts: its stop is not news to the page. */
static int restarting;
static unsigned char scan_security[FM_SETUP_NETWORKS];
static volatile int result_event;
static volatile int result_status;
static int wifi_stopping;

#ifdef XPP_TARGET
extern int dispatch_get_milliseconds(int *milliseconds);
extern int dispatch_delay_request(int milliseconds);
#else
extern void dispatch_get_ticks(int *ticks);
#endif

static uint32_t ticks_now(void)
{
#ifdef XPP_TARGET
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    return (uint32_t)milliseconds;
#else
    int ticks = 0;
    dispatch_get_ticks(&ticks);
    return (uint32_t)ticks * 10u;
#endif
}

static void publish_wifi(enum FM_SetupWifi wifi)
{
    struct FM_SetupState *state = FM_Setup__edit();
    if (state->wifi == wifi)
        return;
    state->wifi = wifi;
    FM_Setup__changed();
}

/* What the step's failure means, in the page's words. */
static const char *failure_text(enum FM_SetupFailure failure, int code)
{
    switch (failure) {
    case FM_SETUP_FAILURE_WORKER: return "The network task did not start.";
    case FM_SETUP_FAILURE_BUSY: return "Wi-Fi is busy with another job.";
    case FM_SETUP_FAILURE_KEYBOARD: return "The keyboard did not open.";
    case FM_SETUP_FAILURE_PASSWORD: return "%s needs a password.";
    case FM_SETUP_FAILURE_LINK: return "The connection to %s was lost.";
    default: break;
    }
    if (code == X70_WIFI_ERROR_KEY)
        return "%s refused the password.";
    if (code == X70_WIFI_ERROR_TIMEOUT)
        return failure == FM_SETUP_FAILURE_WIFI_START ? "Wi-Fi did not start in time." :
               failure == FM_SETUP_FAILURE_SCAN ? "The network search timed out." :
               "Joining %s timed out.";
    return failure == FM_SETUP_FAILURE_WIFI_START ? "Wi-Fi did not start." :
           failure == FM_SETUP_FAILURE_SCAN ? "The network search failed." :
           "Could not join %s.";
}

/* FAILED, with the step that failed, its status and what it means. */
static void publish_failure(enum FM_SetupFailure failure, int code)
{
    struct FM_SetupState *state = FM_Setup__edit();
    if (state->wifi == FM_SETUP_WIFI_FAILED && state->wifi_error.failure == failure &&
        state->wifi_error.code == code)
        return;
    state->wifi = FM_SETUP_WIFI_FAILED;
    FM_Setup__fail(&state->wifi_error, failure, code, failure_text(failure, code), join_ssid);
    FM_Setup__changed();
}

static void publish_ssid(const char *ssid)
{
    struct FM_SetupState *state = FM_Setup__edit();
    char copy[FM_SETUP_SSID_BYTES] = {0};
    FM_Setup__copy_text(copy, sizeof copy, ssid);
    if (memcmp(state->ssid, copy, sizeof copy) == 0)
        return;
    memcpy(state->ssid, copy, sizeof copy);
    FM_Setup__changed();
}

static int signal_bars(int signal)
{
    if (signal >= -45) return 4;
    if (signal >= -60) return 3;
    if (signal >= -70) return 2;
    if (signal >= -85) return 1;
    return 0;
}

static int network_saved(const struct x70_wifi_scan_entry *entry)
{
    return x70_wifi_networks_find(entry->ssid, entry->ssid_length) >= 0;
}

/* A row for each name: a hidden network has none, and one network heard
 * from several access points or bands shows once, at its strongest. */
static void publish_scan(const struct x70_wifi_result *result)
{
    struct FM_SetupState *state = FM_Setup__edit();
    struct FM_SetupNetwork networks[FM_SETUP_NETWORKS];
    int strongest[FM_SETUP_NETWORKS];
    unsigned int count = 0;
    int index;
    int changed = 0;

    memset(networks, 0, sizeof networks);
    memset(scan_security, 0, sizeof scan_security);
    for (index = 0; result->scan && index < result->scan_count; ++index) {
        const struct x70_wifi_scan_entry *entry = &result->scan[index];
        char ssid[sizeof networks[0].ssid];
        unsigned int length = entry->ssid_length;
        unsigned int row;
        if (length >= sizeof ssid)
            length = sizeof ssid - 1;
        memset(ssid, 0, sizeof ssid);
        memcpy(ssid, entry->ssid, length);
        if (!ssid[0])
            continue;
        for (row = 0; row < count && strcmp(networks[row].ssid, ssid) != 0; ++row) {
        }
        if (row == count) {
            if (count == FM_SETUP_NETWORKS)
                continue;
            ++count;
            memcpy(networks[row].ssid, ssid, sizeof ssid);
            networks[row].saved = (uint8_t)network_saved(entry);
        } else if (entry->signal <= strongest[row]) {
            continue;
        }
        strongest[row] = entry->signal;
        scan_security[row] = entry->security;
        networks[row].signal = (int8_t)signal_bars(entry->signal);
        networks[row].secured = entry->security != X70_WIFI_OPEN;
    }
    if (state->network_count != count
            || memcmp(state->networks, networks, sizeof networks) != 0) {
        memcpy(state->networks, networks, sizeof networks);
        state->network_count = (uint8_t)count;
        changed = 1;
    }
    {
        enum FM_SetupWifi link = x70_wifi_link_state() == X70_WIFI_LINK_CONNECTED
                                     ? FM_SETUP_WIFI_CONNECTED
                                     : FM_SETUP_WIFI_OFF;
        if (state->wifi != link) {
            state->wifi = link;
            changed = 1;
        }
    }
    if (changed)
        FM_Setup__changed();
}

/* A failed result's status: the stock timeout keeps its own code. */
static int event_status(int event, int status)
{
    if (event == X70_WIFI_EVENT_TIMEOUT)
        return X70_WIFI_ERROR_TIMEOUT;
    return status != X70_WIFI_OK ? status : X70_WIFI_ERROR_STOCK;
}

static void wifi_callback(void *context, const struct x70_wifi_result *result)
{
    (void)context;
    if (!result)
        return;
    result_status = result->status;
    result_event = result->event;
    __sync_synchronize();
    if (restarting)
        return;

    if (result->event == X70_WIFI_EVENT_SCANNED && result->status == X70_WIFI_OK) {
        publish_scan(result);
    } else if (result->event == X70_WIFI_EVENT_JOINED
            && result->status == X70_WIFI_OK) {
        publish_ssid(join_ssid);
        publish_wifi(FM_SETUP_WIFI_CONNECTED);
    } else if (result->event == X70_WIFI_EVENT_FAILED
            || result->event == X70_WIFI_EVENT_TIMEOUT
            || result->status != X70_WIFI_OK) {
        int status = event_status(result->event, result->status);
        if (active_job == WIFI_JOB_JOIN)
            FM_Setup__edit()->wifi_password_refused =
                (uint8_t)(join_typed && status == X70_WIFI_ERROR_KEY);
        publish_failure(active_job == WIFI_JOB_SCAN ? FM_SETUP_FAILURE_SCAN :
                        active_job == WIFI_JOB_JOIN ? FM_SETUP_FAILURE_JOIN :
                        FM_SETUP_FAILURE_LINK, status);
    } else if (result->event == X70_WIFI_EVENT_LEFT
            || result->event == X70_WIFI_EVENT_STOPPED) {
        publish_ssid(0);
        publish_wifi(FM_SETUP_WIFI_OFF);
    }
}

static void wifi_delay(void)
{
#ifdef XPP_TARGET
    (void)dispatch_delay_request(10);
#else
    x70_task_sleep(&wait_task, 1);
#endif
}

static int wait_for(int event)
{
    for (;;) {
        (void)x70_wifi_poll(ticks_now());
        __sync_synchronize();
        if (result_event != 0)
            return result_event == event && result_status == X70_WIFI_OK
                       ? X70_WIFI_OK : event_status(result_event, result_status);
        wifi_delay();
    }
}

static int wait_for_network_card(void)
{
#ifdef XPP_CARDIO_STOCK_GATE
    const uint32_t start = ticks_now();
    while (FM_Cardio_busy() || !FM_Cardio_ready() || FM_Cardio_stockBusy()) {
        if (x70_lifetime_stopping() || ticks_now() - start >= 20000u)
            return X70_WIFI_ERROR_STOCK;
        wifi_delay();
    }
#endif
    return X70_WIFI_OK;
}

static int finish_network_card(int status)
{
    if (status != X70_WIFI_OK) return status;
    do {
        status = x70_wifi_networks_card_poll(&networks_card);
        if (status == 0) wifi_delay();
    } while (status == 0);
    return status > 0 ? X70_WIFI_OK : status;
}

static int load_networks(void)
{
    int status = wait_for_network_card();
    if (status == X70_WIFI_OK)
        status = finish_network_card(x70_wifi_networks_card_load(&networks_card));
    if (status != X70_WIFI_OK) x70_wifi_networks_clear();
    return status;
}

static void save_joined_network(int security)
{
    const int ssid_length = (int)strlen(join_ssid);
    const int key_length = (int)strlen(join_password);
    if (wait_for_network_card() != X70_WIFI_OK ||
        x70_wifi_networks_put(join_ssid, ssid_length, security, join_password, key_length) < 0)
        return;
    if (finish_network_card(x70_wifi_networks_card_save(&networks_card)) != X70_WIFI_OK) {
        (void)x70_wifi_networks_remove(join_ssid, ssid_length);
        return;
    }
    struct FM_SetupState *state = FM_Setup__edit();
    unsigned int index;
    for (index = 0; index < state->network_count; ++index) {
        if (strcmp(state->networks[index].ssid, join_ssid) == 0) {
            state->networks[index].saved = 1;
            FM_Setup__changed();
            break;
        }
    }
}

static int start_wifi(void)
{
    int status;
    if (x70_wifi_owner() == wifi_owner)
        return X70_WIFI_OK;
    result_event = 0;
    result_status = X70_WIFI_OK;
    status = x70_wifi_start(wifi_owner, wifi_callback, 0,
                            WIFI_START_TIMEOUT_MS, ticks_now());
    if (status != X70_WIFI_OK)
        return status;
    return wait_for(X70_WIFI_EVENT_STARTED);
}

FM_NET_WORKER_JOB(scan_job);
static int scan_job(void *context)
{
    int status;
    (void)context;
    (void)load_networks();
    status = start_wifi();
    if (status != X70_WIFI_OK) {
        publish_failure(FM_SETUP_FAILURE_WIFI_START, status);
        active_job = WIFI_JOB_NONE;
        return status;
    }

    result_event = 0;
    result_status = X70_WIFI_OK;
    status = x70_wifi_scan(wifi_owner, wifi_callback, 0,
                           WIFI_SCAN_TIMEOUT_MS, ticks_now());
    if (status == X70_WIFI_OK)
        status = wait_for(X70_WIFI_EVENT_SCANNED);
    if (status == X70_WIFI_OK) {
        active_job = WIFI_JOB_NONE;
        return 0;
    }
    publish_failure(FM_SETUP_FAILURE_SCAN, status);
    active_job = WIFI_JOB_NONE;
    return status;
}

static void stop_after_failed_join(void)
{
    restarting = 1;
    result_event = 0;
    result_status = X70_WIFI_OK;
    if (x70_wifi_stop(wifi_owner, wifi_callback, 0, WIFI_STOP_TIMEOUT_MS,
                      ticks_now()) != X70_WIFI_OK
            || wait_for(X70_WIFI_EVENT_STOPPED) != X70_WIFI_OK)
        (void)x70_wifi_release(wifi_owner);
    restarting = 0;
}

static int find_scan_security(const char *ssid)
{
    const struct FM_SetupState *state = FM_Setup_state();
    unsigned int index;
    for (index = 0; index < state->network_count; ++index) {
        if (strcmp(state->networks[index].ssid, ssid) == 0)
            return scan_security[index];
    }
    return X70_WIFI_WPA2;
}

FM_NET_WORKER_JOB(join_job);
static int join_job(void *context)
{
    int status;
    int saved;
    int security = X70_WIFI_OPEN;
    (void)context;
    const int networks_loaded = load_networks() == X70_WIFI_OK;
    status = start_wifi();
    if (status != X70_WIFI_OK) {
        publish_failure(FM_SETUP_FAILURE_WIFI_START, status);
        active_job = WIFI_JOB_NONE;
        return status;
    }

    saved = x70_wifi_networks_find(join_ssid, (int)strlen(join_ssid));
    join_typed = saved < 0 && join_has_password;
    result_event = 0;
    result_status = X70_WIFI_OK;
    if (saved >= 0) {
        status = x70_wifi_join_saved(wifi_owner, join_ssid,
                                     (int)strlen(join_ssid), wifi_callback, 0,
                                     WIFI_JOIN_TIMEOUT_MS, ticks_now());
    } else {
        security = find_scan_security(join_ssid);
        if (security != X70_WIFI_OPEN && !join_has_password) {
            publish_failure(FM_SETUP_FAILURE_PASSWORD, 0);
            active_job = WIFI_JOB_NONE;
            return X70_WIFI_ERROR_ARGUMENT;
        } else {
            status = x70_wifi_join(wifi_owner, join_ssid,
                                   (int)strlen(join_ssid), security,
                                   join_has_password ? join_password : 0,
                                   join_has_password
                                       ? (int)strlen(join_password) : 0,
                                   wifi_callback, 0, WIFI_JOIN_TIMEOUT_MS,
                                   ticks_now());
        }
    }
    if (status == X70_WIFI_OK)
        status = wait_for(X70_WIFI_EVENT_JOINED);
    if (status == X70_WIFI_OK) {
        if (networks_loaded && join_typed) save_joined_network(security);
        active_job = WIFI_JOB_NONE;
        return 0;
    }
    /* After a refused key the supplicant does not authenticate with that
     * network again; the next join starts Wi-Fi afresh. */
    FM_Setup__edit()->wifi_password_refused =
        (uint8_t)(join_typed && status == X70_WIFI_ERROR_KEY);
    publish_failure(FM_SETUP_FAILURE_JOIN, status);
    stop_after_failed_join();
    active_job = WIFI_JOB_NONE;
    return status;
}

static int submit_job(enum wifi_job job, fm_net_worker_job worker_job)
{
    int status;
    if (active_job != WIFI_JOB_NONE || fm_net_worker_busy())
        return X70_WIFI_ERROR_BUSY;
    status = fm_net_worker_start();
    if (status != 0)
        return status;
    active_job = job;
    status = fm_net_worker_submit(worker_job, 0);
    if (status != 0)
        active_job = WIFI_JOB_NONE;
    return status == 0 ? X70_WIFI_OK : status;
}

int FM_SetupUpdates__scan(void)
{
    int status;
    if (active_job != WIFI_JOB_NONE || fm_net_worker_busy())
        return X70_WIFI_ERROR_BUSY;
    publish_wifi(FM_SETUP_WIFI_SCANNING);
    status = submit_job(WIFI_JOB_SCAN, scan_job);
    if (status != X70_WIFI_OK)
        publish_failure(status == X70_WIFI_ERROR_BUSY ? FM_SETUP_FAILURE_BUSY :
                        FM_SETUP_FAILURE_WORKER, status == X70_WIFI_ERROR_BUSY ? 0 : status);
    return status;
}

int FM_SetupUpdates__join(const char *ssid, const char *password)
{
    int status;
    if (!ssid || !ssid[0] || strlen(ssid) > X70_WIFI_SSID_MAX
            || (password && strlen(password) > X70_WIFI_KEY_MAX))
        return X70_WIFI_ERROR_ARGUMENT;
    if (active_job != WIFI_JOB_NONE || fm_net_worker_busy())
        return X70_WIFI_ERROR_BUSY;
    FM_Setup__copy_text(join_ssid, sizeof join_ssid, ssid);
    join_has_password = password != 0;
    FM_Setup__copy_text(join_password, sizeof join_password, password);
    publish_ssid(join_ssid);
    publish_wifi(FM_SETUP_WIFI_JOINING);
    status = submit_job(WIFI_JOB_JOIN, join_job);
    if (status != X70_WIFI_OK)
        publish_failure(status == X70_WIFI_ERROR_BUSY ? FM_SETUP_FAILURE_BUSY :
                        FM_SETUP_FAILURE_WORKER, status == X70_WIFI_ERROR_BUSY ? 0 : status);
    return status;
}


static char ask_ssid[X70_WIFI_SSID_MAX + 1];

static int password_valid(const char *text)
{
    return text && text[0];
}

static void password_done(const char *text)
{
    if (text) (void)FM_SetupUpdates__join(ask_ssid, text);
}

/* `prefix` and the network's name in quotes, as an iPhone's join sheet
 * names it. */
static void quoted(char *out, unsigned int capacity, const char *prefix, const char *ssid)
{
    unsigned int at = 0;
    unsigned int i;
    for (i = 0; prefix[i] && at + 1u < capacity; ++i) out[at++] = prefix[i];
    if (at + 1u < capacity) out[at++] = '"';
    for (i = 0; ssid[i] && at + 1u < capacity; ++i) out[at++] = ssid[i];
    if (at + 1u < capacity) out[at++] = '"';
    out[at] = 0;
}

/* The keyboard waits under JOINING while the join runs; the page closes it
 * or refuses the password from the outcome (FM_SetupState.wifi). */
int FM_SetupUpdates__askPassword(const char *ssid)
{
    char title[FM_TEXT_ENTRY_TITLE], waiting[FM_TEXT_ENTRY_TITLE];
    if (!ssid || !ssid[0] || strlen(ssid) > X70_WIFI_SSID_MAX)
        return X70_WIFI_ERROR_ARGUMENT;
    struct FM_SetupState *state = FM_Setup__edit();
    FM_Setup__copy_text(ask_ssid, sizeof ask_ssid, ssid);
    if (state->wifi_password_refused) {
        state->wifi_password_refused = 0;
        FM_Setup__changed();
    }
    quoted(title, sizeof title, "JOIN ", ssid);
    quoted(waiting, sizeof waiting, "JOINING ", ssid);
    if (!FM_TextEntry_open(&(struct FM_TextEntryRequest){
            .title = title, .initial = "", .action = "JOIN", .waiting = waiting,
            .maximum = FM_TEXT_ENTRY_MAX, .validate = password_valid, .done = password_done})) {
        publish_failure(FM_SETUP_FAILURE_KEYBOARD, 0);
        return X70_WIFI_ERROR_STATE;
    }
    return X70_WIFI_OK;
}

/* Stops the job's task and the stock station service. 0 when stopped;
 * nonzero while the job or the service still has work in flight. */
int FM_SetupUpdates__stop_wifi(void)
{
    int status;

    if (active_job != WIFI_JOB_NONE)
        return 1;
    if (x70_wifi_owner() == wifi_owner) {
        if (!wifi_stopping) {
            result_event = 0;
            result_status = X70_WIFI_OK;
            status = x70_wifi_stop(wifi_owner, wifi_callback, 0,
                                   WIFI_STOP_TIMEOUT_MS, ticks_now());
            if (status == X70_WIFI_OK) {
                wifi_stopping = 1;
                if (x70_wifi_owner() == wifi_owner)
                    return 1;
                wifi_stopping = 0;
            } else if (status == X70_WIFI_ERROR_OWNER) {
                wifi_stopping = 0;
            } else if (status == X70_WIFI_ERROR_BUSY ||
                       status == X70_WIFI_ERROR_STATE) {
                return 1;
            } else {
                (void)x70_wifi_release(wifi_owner);
                if (x70_wifi_owner() == wifi_owner)
                    return 1;
                wifi_stopping = 0;
            }
        } else {
            (void)x70_wifi_poll(ticks_now());
            if (x70_wifi_owner() == wifi_owner) {
                if (x70_wifi_link_state() == X70_WIFI_LINK_FAILED) {
                    (void)x70_wifi_release(wifi_owner);
                    if (x70_wifi_owner() == wifi_owner)
                        return 1;
                } else {
                    return 1;
                }
            }
            wifi_stopping = 0;
        }
    }
#ifdef XPP_TARGET
    return 0;
#else
    return x70_task_stop(&wait_task) == 0 ? 0 : 1;
#endif
}
