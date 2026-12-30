#if FM_CAPTURE_PROGRESS
#include "fm_trace_format.h"
#else
#define FM_TRACE_OBSERVE(name, a, b) ((void)0)
#endif
/* Portable station Wi-Fi state machine. Stock callbacks only publish a
 * result; all user callbacks run from x70_wifi_poll in the owner task. */
#include <stddef.h>
#include <stdint.h>

#include "x70_wifi_control.h"
#include "private/x70_wifi_stock.h"

enum x70_wifi_operation {
    X70_WIFI_OP_NONE = 0,
    X70_WIFI_OP_START,
    X70_WIFI_OP_SCAN,
    X70_WIFI_OP_JOIN,
    X70_WIFI_OP_LEAVE,
    X70_WIFI_OP_STOP
};

static struct {
    void *owner;
    int link;
    int op;
    x70_wifi_callback callback;
    void *context;
    uint32_t started;
    uint32_t timeout;
    /* Key refusals when the join began: one more ends it. */
    unsigned int key_refusals;

    int init_submitted;
    int start_submitted;
    volatile int init_done;
    volatile int start_done;
    volatile int scan_done;
    volatile int join_done;
    volatile int leave_done;
    volatile int stop_done;
    volatile int init_status;
    volatile int start_status;
    volatile int join_status;
    volatile int stop_status;

    struct x70_wifi_lease lease;
    struct x70_wifi_scan_entry scan[X70_WIFI_SCAN_MAX];
    int scan_count;
    struct x70_wifi_stock_scan_entry scan_rows[X70_WIFI_SCAN_MAX];
    volatile int scan_row_count;
    volatile int link_signal;
} wifi;

static uint32_t swap32(uint32_t value)
{
    return ((value & 0xffu) << 24) | ((value & 0xff00u) << 8) |
           ((value >> 8) & 0xff00u) | (value >> 24);
}

static void zero_bytes(void *destination, int length)
{
    unsigned char *bytes = destination;
    int index;
    for (index = 0; index < length; ++index)
        bytes[index] = 0;
}

static void copy_bytes(void *destination, const void *source, int length)
{
    unsigned char *to = destination;
    const unsigned char *from = source;
    int index;
    for (index = 0; index < length; ++index)
        to[index] = from[index];
}

static void reset_operation(void)
{
    wifi.init_submitted = 0;
    wifi.start_submitted = 0;
    wifi.init_done = 0;
    wifi.start_done = 0;
    wifi.scan_done = 0;
    wifi.join_done = 0;
    wifi.leave_done = 0;
    wifi.stop_done = 0;
    wifi.init_status = 0;
    wifi.start_status = 0;
    wifi.join_status = 0;
    wifi.stop_status = 0;
    wifi.scan_row_count = 0;
    zero_bytes(&wifi.lease, sizeof(wifi.lease));
}

/* -- stock completion publishers ------------------------------------ */

static void wifi_init_complete(int status)
{
    wifi.init_status = status;
    __sync_synchronize();
    wifi.init_done = 1;
}

static int wifi_start_complete(int status)
{
    wifi.start_status = status;
    __sync_synchronize();
    wifi.start_done = 1;
    return 0;
}

static int wifi_rssi_complete(struct x70_wifi_stock_peer *peers)
{
    if (peers != 0 && peers[0].active != 0) {
        unsigned int signal = peers[0].signal;
        wifi.link_signal = signal <= 220 ? (int)(signal / 2) - 110 : 0;
    }
    return 0;
}

static int wifi_scan_complete(void)
{
#ifndef XP4_TARGET
    wifi.scan_row_count = x70_wifi_stock_read_scan(
        wifi.scan_rows, X70_WIFI_SCAN_MAX);
#endif
    __sync_synchronize();
    wifi.scan_done = 1;
    return 0;
}

static void read_dns(void)
{
    struct x70_wifi_stock_lease *lease = x70_wifi_stock_lease();
    if (lease == 0)
        return;
    wifi.lease.dns[0] = swap32(lease->dns[0]);
    wifi.lease.dns[1] = swap32(lease->dns[1]);
    if (wifi.lease.address == 0)
        wifi.lease.address = swap32(lease->binding_address);
    if (wifi.lease.mask == 0)
        wifi.lease.mask = swap32(lease->mask);
    if (wifi.lease.router == 0)
        wifi.lease.router = swap32(lease->router);
}

static int wifi_join_complete(int status, const unsigned char *address,
                              unsigned int router, unsigned int host_address,
                              unsigned int mask)
{
    wifi.join_status = status;
    zero_bytes(&wifi.lease, sizeof(wifi.lease));
    if (address != 0)
        copy_bytes(wifi.lease.bssid, address, 6);
    wifi.lease.router = router;
    wifi.lease.address = host_address;
    wifi.lease.mask = mask;
    if (status == 0)
        read_dns();
    __sync_synchronize();
    wifi.join_done = 1;
    return 0;
}

static int wifi_leave_complete(int status, const unsigned char *address,
                               unsigned int router, unsigned int host_address,
                               unsigned int mask)
{
    (void)status;
    (void)address;
    (void)router;
    (void)host_address;
    (void)mask;
    __sync_synchronize();
    wifi.leave_done = 1;
    return 0;
}

static int wifi_timeout_leave_complete(int status, const unsigned char *address,
                                       unsigned int router,
                                       unsigned int host_address,
                                       unsigned int mask)
{
    (void)status;
    (void)address;
    (void)router;
    (void)host_address;
    (void)mask;
    return 0;
}

static void wifi_stop_complete(int status)
{
    wifi.stop_status = status;
    __sync_synchronize();
    wifi.stop_done = 1;
}

/* -- results --------------------------------------------------------- */

static int finish_operation(int event, int status)
{
    x70_wifi_callback callback = wifi.callback;
    void *context = wifi.context;
    struct x70_wifi_result result;

    FM_TRACE_OBSERVE(wifi_result, event, status);
    result.event = event;
    result.status = status;
    result.signal = wifi.link_signal;
    result.scan = 0;
    result.scan_count = 0;
    zero_bytes(&result.lease, sizeof(result.lease));
    if (event == X70_WIFI_EVENT_SCANNED) {
        result.scan = wifi.scan;
        result.scan_count = wifi.scan_count;
    } else if (event == X70_WIFI_EVENT_JOINED) {
        result.lease = wifi.lease;
    }
    wifi.op = X70_WIFI_OP_NONE;
    wifi.callback = 0;
    wifi.context = 0;
    if (callback != 0)
        callback(context, &result);
    return 1;
}

static int fail_operation(int status)
{
    return finish_operation(X70_WIFI_EVENT_FAILED, status);
}

/* Stock keeps trying a join it was given; leaving ends it. */
static void abandon_join(void)
{
    wifi.link = X70_WIFI_LINK_READY;
    (void)x70_wifi_stock_station_request(
        1, 0, 0, 0, 0, 0, wifi_timeout_leave_complete);
}

static int timeout_operation(void)
{
    int operation = wifi.op;
    if (operation == X70_WIFI_OP_JOIN) {
        abandon_join();
    } else if (operation == X70_WIFI_OP_START) {
        wifi.link = X70_WIFI_LINK_FAILED;
    } else if (operation == X70_WIFI_OP_LEAVE) {
        wifi.link = X70_WIFI_LINK_CONNECTED;
    } else if (operation == X70_WIFI_OP_STOP) {
        wifi.link = X70_WIFI_LINK_FAILED;
    }
    return finish_operation(X70_WIFI_EVENT_TIMEOUT, X70_WIFI_ERROR_TIMEOUT);
}

/* -- scan projection ------------------------------------------------- */

static unsigned char channel_for_frequency(int frequency)
{
    if (frequency == 2484)
        return 14;
    if (frequency >= 2412 && frequency <= 2472)
        return (unsigned char)((frequency - 2407) / 5);
    if (frequency >= 5000 && frequency <= 5900)
        return (unsigned char)((frequency - 5000) / 5);
    return 0;
}

static unsigned char security_for_entry(struct x70_wifi_stock_scan_entry *entry)
{
    if (entry->rsn_key_management == 1 || entry->rsn_key_management == 2)
        return X70_WIFI_WPA2;
    if (entry->wpa_key_management == 1 || entry->wpa_key_management == 2)
        return X70_WIFI_WPA;
    if (entry->privacy != 0)
        return X70_WIFI_WEP;
    return X70_WIFI_OPEN;
}

static void sort_scan(void)
{
    int index, other;
    for (index = 1; index < wifi.scan_count; ++index) {
        struct x70_wifi_scan_entry value = wifi.scan[index];
        other = index;
        while (other > 0 && wifi.scan[other - 1].signal < value.signal) {
            wifi.scan[other] = wifi.scan[other - 1];
            --other;
        }
        wifi.scan[other] = value;
    }
}

/* Stock adds a row named "NVRAM WARNING: Err = 0x.." with no BSSID when the
 * module's NVRAM fails its check (overlay_object_get_scan_results); a row
 * without a BSSID is no network. */
static int no_bssid(const unsigned char *bssid)
{
    int index;
    for (index = 0; index < 6; ++index)
        if (bssid[index])
            return 0;
    return 1;
}

static int project_scan(void)
{
    int rows = wifi.scan_row_count;
    int count = 0;
    int index;
    if (rows > X70_WIFI_SCAN_MAX)
        rows = X70_WIFI_SCAN_MAX;
    for (index = 0; index < rows; ++index) {
        struct x70_wifi_scan_entry *target = &wifi.scan[count];
        struct x70_wifi_stock_scan_entry *source = &wifi.scan_rows[index];
        int length = source->ssid_length;
        if (no_bssid(source->bssid))
            continue;
        ++count;
        if (length > X70_WIFI_SSID_MAX)
            length = X70_WIFI_SSID_MAX;
        zero_bytes(target, sizeof(*target));
        copy_bytes(target->ssid, source->ssid, length);
        target->ssid_length = (unsigned char)length;
        copy_bytes(target->bssid, source->bssid, 6);
        target->channel = channel_for_frequency(source->frequency);
        if (source->signal < -128)
            target->signal = -128;
        else if (source->signal > 127)
            target->signal = 127;
        else
            target->signal = (signed char)source->signal;
        target->security = security_for_entry(source);
        target->flags = source->wps != 0 ? 0x10 : 0;
    }
    wifi.scan_count = count;
    sort_scan();
    return count;
}

/* -- public operations ---------------------------------------------- */

int x70_wifi_start(void *owner, x70_wifi_callback callback, void *context,
                   uint32_t timeout_ms, uint32_t now_ms)
{
    if (owner == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    if (wifi.owner != 0 && wifi.owner != owner)
        return X70_WIFI_ERROR_OWNER;
    if (wifi.op != X70_WIFI_OP_NONE)
        return X70_WIFI_ERROR_BUSY;
    if (wifi.link != X70_WIFI_LINK_IDLE && wifi.link != X70_WIFI_LINK_FAILED)
        return X70_WIFI_ERROR_STATE;
    {
        int mode = x70_wifi_stock_mode();
        if (mode != 0 && mode != 1)
            return X70_WIFI_ERROR_STATE;
    }
    reset_operation();
    wifi.link_signal = 0;
    wifi.owner = owner;
    wifi.link = X70_WIFI_LINK_STARTING;
    wifi.op = X70_WIFI_OP_START;
    FM_TRACE_OBSERVE(wifi_request, wifi.op, timeout_ms);
    wifi.callback = callback;
    wifi.context = context;
    wifi.started = now_ms;
    wifi.timeout = timeout_ms;
    if (x70_wifi_stock_mode() == 0) {
        if (x70_wifi_stock_initialize(wifi_init_complete) != 0) {
            wifi.link = X70_WIFI_LINK_FAILED;
            wifi.op = X70_WIFI_OP_NONE;
            return X70_WIFI_ERROR_STOCK;
        }
        wifi.init_submitted = 1;
    } else {
        wifi.init_done = 1;
        wifi.init_status = 0;
    }
    return X70_WIFI_OK;
}

int x70_wifi_scan(void *owner, x70_wifi_callback callback, void *context,
                  uint32_t timeout_ms, uint32_t now_ms)
{
    if (owner == 0 || wifi.owner != owner)
        return X70_WIFI_ERROR_OWNER;
    if (wifi.op != X70_WIFI_OP_NONE)
        return X70_WIFI_ERROR_BUSY;
    if (wifi.link != X70_WIFI_LINK_READY &&
        wifi.link != X70_WIFI_LINK_CONNECTED)
        return X70_WIFI_ERROR_STATE;
    reset_operation();
    wifi.op = X70_WIFI_OP_SCAN;
    FM_TRACE_OBSERVE(wifi_request, wifi.op, timeout_ms);
    wifi.callback = callback;
    wifi.context = context;
    wifi.started = now_ms;
    wifi.timeout = timeout_ms;
    if (x70_wifi_stock_scan(wifi_scan_complete) != 0) {
        wifi.op = X70_WIFI_OP_NONE;
        wifi.callback = 0;
        wifi.context = 0;
        return X70_WIFI_ERROR_STOCK;
    }
    return X70_WIFI_OK;
}

static int join_arguments(const void *ssid, int ssid_length, int security,
                          const void *key, int key_length)
{
    const unsigned char *key_bytes = key;
    int index;
    if (ssid == 0 || ssid_length < 1 || ssid_length > X70_WIFI_SSID_MAX)
        return 0;
    if (security < X70_WIFI_OPEN || security > X70_WIFI_WPA2)
        return 0;
    if (key_length < 0 || key_length > X70_WIFI_KEY_MAX)
        return 0;
    if (key_length != 0 && key == 0)
        return 0;
    if (security == X70_WIFI_OPEN && key_length != 0)
        return 0;
    if (security == X70_WIFI_WEP) {
        if (!(key_length == 0 || key_length == 5 || key_length == 13 ||
              key_length == 10 || key_length == 26))
            return 0;
        if (key_length == 10 || key_length == 26) {
            for (index = 0; index < key_length; ++index)
                if (!((key_bytes[index] >= '0' && key_bytes[index] <= '9') ||
                      (key_bytes[index] >= 'a' && key_bytes[index] <= 'f') ||
                      (key_bytes[index] >= 'A' && key_bytes[index] <= 'F')))
                    return 0;
        }
    }
    if (security == X70_WIFI_WPA || security == X70_WIFI_WPA2) {
        if (key_length >= 8 && key_length <= 63)
            return 1;
        if (key_length != 64)
            return 0;
        for (index = 0; index < key_length; ++index)
            if (!((key_bytes[index] >= '0' && key_bytes[index] <= '9') ||
                  (key_bytes[index] >= 'a' && key_bytes[index] <= 'f') ||
                  (key_bytes[index] >= 'A' && key_bytes[index] <= 'F')))
                return 0;
    }
    return 1;
}

int x70_wifi_join(void *owner, const void *ssid, int ssid_length, int security,
                  const void *key, int key_length, x70_wifi_callback callback,
                  void *context, uint32_t timeout_ms, uint32_t now_ms)
{
    if (owner == 0 || wifi.owner != owner)
        return X70_WIFI_ERROR_OWNER;
    if (!join_arguments(ssid, ssid_length, security, key, key_length))
        return X70_WIFI_ERROR_ARGUMENT;
    if (wifi.op != X70_WIFI_OP_NONE)
        return X70_WIFI_ERROR_BUSY;
    if (wifi.link != X70_WIFI_LINK_READY)
        return X70_WIFI_ERROR_STATE;
    reset_operation();
    wifi.link_signal = 0;
    wifi.op = X70_WIFI_OP_JOIN;
    FM_TRACE_OBSERVE(wifi_request, wifi.op, timeout_ms);
    wifi.link = X70_WIFI_LINK_JOINING;
    wifi.callback = callback;
    wifi.context = context;
    wifi.started = now_ms;
    wifi.timeout = timeout_ms;
    wifi.key_refusals = x70_wifi_stock_key_refusals();
    if (x70_wifi_stock_station_request(0, ssid, ssid_length, security, key,
                                       key_length, wifi_join_complete) != 0) {
        wifi.link = X70_WIFI_LINK_READY;
        wifi.op = X70_WIFI_OP_NONE;
        wifi.callback = 0;
        wifi.context = 0;
        return X70_WIFI_ERROR_STOCK;
    }
    return X70_WIFI_OK;
}

int x70_wifi_join_saved(void *owner, const void *ssid, int ssid_length,
                        x70_wifi_callback callback, void *context,
                        uint32_t timeout_ms, uint32_t now_ms)
{
    int index = x70_wifi_networks_find(ssid, ssid_length);
    const struct x70_wifi_saved_network *network;
    if (index < 0)
        return X70_WIFI_ERROR_ARGUMENT;
    network = x70_wifi_networks_get(index);
    if (network == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    return x70_wifi_join(owner, network->ssid, network->ssid_length,
                         network->security, network->key, network->key_length,
                         callback, context, timeout_ms, now_ms);
}

int x70_wifi_leave(void *owner, x70_wifi_callback callback, void *context,
                   uint32_t timeout_ms, uint32_t now_ms)
{
    if (owner == 0 || wifi.owner != owner)
        return X70_WIFI_ERROR_OWNER;
    if (wifi.op != X70_WIFI_OP_NONE)
        return X70_WIFI_ERROR_BUSY;
    if (wifi.link == X70_WIFI_LINK_READY || wifi.link == X70_WIFI_LINK_IDLE)
        return X70_WIFI_OK;
    if (wifi.link != X70_WIFI_LINK_CONNECTED)
        return X70_WIFI_ERROR_STATE;
    reset_operation();
    wifi.op = X70_WIFI_OP_LEAVE;
    FM_TRACE_OBSERVE(wifi_request, wifi.op, timeout_ms);
    wifi.link = X70_WIFI_LINK_LEAVING;
    wifi.callback = callback;
    wifi.context = context;
    wifi.started = now_ms;
    wifi.timeout = timeout_ms;
    if (x70_wifi_stock_station_request(1, 0, 0, 0, 0, 0,
                                       wifi_leave_complete) != 0) {
        wifi.link = X70_WIFI_LINK_CONNECTED;
        wifi.op = X70_WIFI_OP_NONE;
        wifi.callback = 0;
        wifi.context = 0;
        return X70_WIFI_ERROR_STOCK;
    }
    return X70_WIFI_OK;
}

int x70_wifi_stop(void *owner, x70_wifi_callback callback, void *context,
                  uint32_t timeout_ms, uint32_t now_ms)
{
    if (owner == 0 || wifi.owner != owner)
        return X70_WIFI_ERROR_OWNER;
    if (wifi.op != X70_WIFI_OP_NONE)
        return X70_WIFI_ERROR_BUSY;
    if (wifi.link == X70_WIFI_LINK_IDLE) {
        wifi.owner = 0;
        return X70_WIFI_OK;
    }
    reset_operation();
    wifi.op = X70_WIFI_OP_STOP;
    FM_TRACE_OBSERVE(wifi_request, wifi.op, timeout_ms);
    wifi.link = X70_WIFI_LINK_STOPPING;
    wifi.callback = callback;
    wifi.context = context;
    wifi.started = now_ms;
    wifi.timeout = timeout_ms;
    if (x70_wifi_stock_stop(wifi_stop_complete) != 0) {
        wifi.link = X70_WIFI_LINK_FAILED;
        wifi.op = X70_WIFI_OP_NONE;
        wifi.callback = 0;
        wifi.context = 0;
        return X70_WIFI_ERROR_STOCK;
    }
    return X70_WIFI_OK;
}

int x70_wifi_poll(uint32_t now_ms)
{
    int operation = wifi.op;
    __sync_synchronize();
    if (operation == X70_WIFI_OP_NONE)
        return 0;

    if (operation == X70_WIFI_OP_START) {
        if (wifi.start_done) {
            if (wifi.start_status == 0) {
                wifi.link = X70_WIFI_LINK_READY;
                return finish_operation(X70_WIFI_EVENT_STARTED, 0);
            }
            wifi.link = X70_WIFI_LINK_FAILED;
            return fail_operation(X70_WIFI_ERROR_STOCK);
        }
        if (wifi.init_done && !wifi.start_submitted) {
            if (wifi.init_status != 0) {
                wifi.link = X70_WIFI_LINK_FAILED;
                return fail_operation(X70_WIFI_ERROR_STOCK);
            }
            if (x70_wifi_stock_start_station(wifi_start_complete,
                                             wifi_rssi_complete) != 0) {
                wifi.link = X70_WIFI_LINK_FAILED;
                return fail_operation(X70_WIFI_ERROR_STOCK);
            }
            wifi.start_submitted = 1;
            return 0;
        }
    } else if (operation == X70_WIFI_OP_SCAN) {
        if (wifi.scan_done) {
#ifdef XP4_TARGET
            /* XP4's getter issues a driver command. Like stock, read the
             * cache from the owner, not inside ScanResultComplete. */
            wifi.scan_row_count = x70_wifi_stock_read_scan(
                wifi.scan_rows, X70_WIFI_SCAN_MAX);
#endif
            project_scan();
            return finish_operation(X70_WIFI_EVENT_SCANNED, 0);
        }
    } else if (operation == X70_WIFI_OP_JOIN) {
        if (wifi.join_done) {
            if (wifi.join_status == 0) {
                wifi.link = X70_WIFI_LINK_CONNECTED;
                return finish_operation(X70_WIFI_EVENT_JOINED, 0);
            }
            wifi.link = X70_WIFI_LINK_READY;
            return fail_operation(X70_WIFI_ERROR_STOCK);
        }
        /* Stock retries a refused key until the deadline; the first
         * refusal is the answer. */
        if (x70_wifi_stock_key_refusals() != wifi.key_refusals) {
            abandon_join();
            return fail_operation(X70_WIFI_ERROR_KEY);
        }
    } else if (operation == X70_WIFI_OP_LEAVE) {
        if (wifi.leave_done) {
            wifi.link = X70_WIFI_LINK_READY;
            return finish_operation(X70_WIFI_EVENT_LEFT, 0);
        }
    } else if (operation == X70_WIFI_OP_STOP) {
        if (wifi.stop_done) {
            if (wifi.stop_status == 0) {
                wifi.link = X70_WIFI_LINK_IDLE;
                wifi.owner = 0;
                return finish_operation(X70_WIFI_EVENT_STOPPED, 0);
            }
            wifi.link = X70_WIFI_LINK_FAILED;
            return fail_operation(X70_WIFI_ERROR_STOCK);
        }
    }

    if (wifi.timeout != 0 &&
        (uint32_t)(now_ms - wifi.started) >= wifi.timeout)
        return timeout_operation();
    return 0;
}

int x70_wifi_release(void *owner)
{
    if (owner == 0 || wifi.owner != owner)
        return X70_WIFI_ERROR_OWNER;
    if (wifi.op != X70_WIFI_OP_NONE)
        return X70_WIFI_ERROR_BUSY;
    if (wifi.link == X70_WIFI_LINK_CONNECTED ||
        wifi.link == X70_WIFI_LINK_JOINING ||
        wifi.link == X70_WIFI_LINK_LEAVING ||
        wifi.link == X70_WIFI_LINK_STOPPING)
        return X70_WIFI_ERROR_STATE;
    wifi.owner = 0;
    wifi.link = X70_WIFI_LINK_IDLE;
    return X70_WIFI_OK;
}

int x70_wifi_link_state(void)
{
    return wifi.link;
}

void *x70_wifi_owner(void)
{
    return wifi.owner;
}

#ifdef X70_WIFI_TEST
void x70_wifi_test_reset(void)
{
    zero_bytes(&wifi, (int)sizeof(wifi));
}
#endif
