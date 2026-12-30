/* Stock adapter. The mod builder resolves each binding against the target's
 * symbols. */
#include <stddef.h>
#include "private/x70_wifi_stock.h"
#include "fm_wifi_events.h"
#include "x70_wifi_control.h"

#if defined(XP4_TARGET) && defined(__arm__)
#define FAR __attribute__((long_call))
#else
#define FAR
#endif

extern FAR int x70_select_wps_station_configuration(int selection);

int FM_Wifi_stationPower(unsigned profile)
{
    if (profile > 2 || x70_wifi_link_state() != X70_WIFI_LINK_CONNECTED) return -1;
    return x70_select_wps_station_configuration((int)profile);
}

typedef void (*x70_stock_queue_callback)(int);
typedef int (*x70_stock_scan_callback)(void);

/* The 124-byte station/AP start configuration received by the stock socket
 * task. Station start reads operation (mode), completion at +116 and the RSSI
 * callback at +120. */
struct x70_stock_station_configuration {
    unsigned int operation;
    unsigned char ssid[32];
    unsigned int ssid_length;
    unsigned int security;
    unsigned char key[68];
    unsigned int enabled;
    int (*complete)(int);
    int (*peers)(struct x70_wifi_stock_peer *);
};

/* The 120-byte request consumed by x70_network_configure_station_mode. */
struct x70_stock_station_request {
    unsigned char ssid[32];
    unsigned char ssid_length;
    unsigned char reserved21[3];
    unsigned int option;
#if defined(XPP_TARGET) || defined(XP4_TARGET)
    unsigned char security;
    unsigned char key[64];
    unsigned char reserved105[3];
#else
    unsigned int security;
    unsigned char key[64];
#endif
    unsigned int key_length;
    x70_wifi_stock_join_callback complete;
    unsigned int mode;
};

#if defined(XPP_TARGET) || defined(XP4_TARGET)
_Static_assert(offsetof(struct x70_stock_station_request, key) == 41,
               "XPP request key starts after the security byte");
#endif
_Static_assert(offsetof(struct x70_stock_station_request, key_length) == 108 &&
               offsetof(struct x70_stock_station_request, complete) == 112 &&
               sizeof(struct x70_stock_station_request) == 120,
               "Stock configured scan request layout");

/* x70_network_sub.mode is the first word of the shared network-sub state. */
struct x70_stock_network_sub_mode {
    unsigned int mode;
};

extern volatile struct x70_stock_network_sub_mode x70_network_sub;
#ifdef XP4_TARGET
extern const volatile unsigned char xp4_netdrv_sub_ready;
extern const volatile uint32_t xp4_netdrv_sub_table[];
#endif
extern void *network_runtime_channel;

extern FAR int x70_socket_queue_initialize(x70_stock_queue_callback *request);
extern FAR int x70_socket_request_configuration(const void *configuration);
extern FAR int x70_station_request_scan(x70_stock_scan_callback *request);
extern FAR int x70_station_request_configured_scan(void *request);
extern FAR int x70_station_request_initialize(x70_stock_queue_callback *request);
extern FAR struct x70_wifi_stock_scan_results *x70_get_wireless_scan_results(void);
extern FAR struct x70_wifi_stock_lease *x70_get_channel_lease(void *channel,
                                                              int selector);

int x70_wifi_stock_mode(void)
{
#ifdef XP4_TARGET
    /* Never jump into an unloaded overlay or create a second stock task.
     * Channel 0x74 publishes ready after clearing its state. Check both
     * ends of its five-word dispatch table before using the wrappers. */
    if (xp4_netdrv_sub_ready != 1 || xp4_netdrv_sub_table[0] != 0x1835 ||
        xp4_netdrv_sub_table[21 * 5] != 0x184a)
        return -1;
#endif
    return (int)x70_network_sub.mode;
}

int x70_wifi_stock_initialize(void (*complete)(int))
{
    x70_stock_queue_callback callback = complete;
    return x70_socket_queue_initialize(&callback);
}

int x70_wifi_stock_start_station(int (*complete)(int),
                                 int (*rssi)(struct x70_wifi_stock_peer *))
{
    struct x70_stock_station_configuration request;
    unsigned int index;
    for (index = 0; index < sizeof(request); ++index)
        ((unsigned char *)&request)[index] = 0;
    request.operation = 1;              /* station mode */
    request.complete = complete;
    request.peers = rssi;
    return x70_socket_request_configuration(&request);
}

int x70_wifi_stock_scan(int (*complete)(void))
{
    x70_stock_scan_callback callback = complete;
    return x70_station_request_scan(&callback);
}

int x70_wifi_stock_station_request(int mode, const void *ssid, int ssid_length,
                                   int security, const void *key, int key_length,
                                   x70_wifi_stock_join_callback complete)
{
    struct x70_stock_station_request request;
    unsigned char *bytes = (unsigned char *)&request;
    int index;
    if (ssid_length < 0 || ssid_length > 32 ||
        key_length < 0 || key_length > 64)
        return -1;
    for (index = 0; index < (int)sizeof(request); ++index)
        bytes[index] = 0;
    if (ssid_length != 0) {
        const unsigned char *source = ssid;
        for (index = 0; index < ssid_length; ++index)
            request.ssid[index] = source[index];
    }
    request.ssid_length = (unsigned char)ssid_length;
    request.option = 0;
    request.security = (unsigned int)security;
    if (key_length != 0) {
        const unsigned char *source = key;
        for (index = 0; index < key_length; ++index)
            request.key[index] = source[index];
    }
    request.key_length = (unsigned int)key_length;
    request.complete = complete;
    request.mode = (unsigned int)mode;
    return x70_station_request_configured_scan(&request);
}

unsigned int x70_wifi_stock_key_refusals(void)
{
    return FM_wifiKeyRefusals();
}

int x70_wifi_stock_stop(void (*complete)(int))
{
    x70_stock_queue_callback callback = complete;
    return x70_station_request_initialize(&callback);
}

int x70_wifi_stock_read_scan(struct x70_wifi_stock_scan_entry *destination,
                             int capacity)
{
    struct x70_wifi_stock_scan_results *results;
    int count, index;
    if (destination == 0 || capacity <= 0)
        return 0;
    results = x70_get_wireless_scan_results();
    if (results == 0 || results->rows == 0)
        return 0;
    count = (int)results->count;
    if (count > capacity)
        count = capacity;
    for (index = 0; index < count; ++index) {
        struct x70_wifi_stock_scan_entry *source = results->rows[index];
        struct x70_wifi_stock_scan_entry *target = &destination[index];
        int byte;
        if (source == 0)
            break;
        for (byte = 0; byte < (int)sizeof(*target); ++byte)
            ((unsigned char *)target)[byte] = ((unsigned char *)source)[byte];
    }
    return index;
}

struct x70_wifi_stock_lease *x70_wifi_stock_lease(void)
{
    if (network_runtime_channel == 0)
        return 0;
    return x70_get_channel_lease(network_runtime_channel, 0);
}
