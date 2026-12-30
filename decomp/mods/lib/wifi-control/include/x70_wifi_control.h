/* Station Wi-Fi control over the stock X70 WLAN service.
 *
 * The owner task starts the stock station service, scans the supplicant's BSS
 * cache, submits one stock station request, and tears the service down through
 * the stock socket-task messages. Stock completion callbacks run in the stock
 * network tasks; they only record the result. User callbacks run from
 * x70_wifi_poll in the owner's task. */
#ifndef X70_WIFI_CONTROL_H
#define X70_WIFI_CONTROL_H

#include <stdint.h>

#define X70_WIFI_SSID_MAX 32
#define X70_WIFI_KEY_MAX 64
#define X70_WIFI_SCAN_MAX 32
#define X70_WIFI_NETWORK_MAX 8
#define X70_WIFI_NETWORKS_TEXT_MAX 4096
#define X70_WIFI_NETWORKS_PATH "FUJIMOD\\NETWORKS.JSN"
#define X70_WIFI_NETWORKS_FOLDER "FUJIMOD"
#define X70_WIFI_NETWORKS_NAME "NETWORKS.JSN"

enum x70_wifi_security {
    X70_WIFI_OPEN = 0,
    X70_WIFI_WEP = 1,
    X70_WIFI_WPA = 2,
    X70_WIFI_WPA2 = 3
};

enum x70_wifi_link {
    X70_WIFI_LINK_IDLE = 0,
    X70_WIFI_LINK_STARTING,
    X70_WIFI_LINK_READY,
    X70_WIFI_LINK_JOINING,
    X70_WIFI_LINK_CONNECTED,
    X70_WIFI_LINK_LEAVING,
    X70_WIFI_LINK_STOPPING,
    X70_WIFI_LINK_FAILED
};

enum x70_wifi_event {
    X70_WIFI_EVENT_STARTED = 1,
    X70_WIFI_EVENT_SCANNED,
    X70_WIFI_EVENT_JOINED,
    X70_WIFI_EVENT_LEFT,
    X70_WIFI_EVENT_STOPPED,
    X70_WIFI_EVENT_FAILED,
    X70_WIFI_EVENT_TIMEOUT
};

enum x70_wifi_status {
    X70_WIFI_OK = 0,
    X70_WIFI_ERROR_STATE = -1,
    X70_WIFI_ERROR_OWNER = -2,
    X70_WIFI_ERROR_ARGUMENT = -3,
    X70_WIFI_ERROR_BUSY = -4,
    X70_WIFI_ERROR_STOCK = -5,
    X70_WIFI_ERROR_TIMEOUT = -6,
    X70_WIFI_ERROR_SPACE = -7,
    X70_WIFI_ERROR_FORMAT = -8,
    /* The network refused the key during the WPA handshake. */
    X70_WIFI_ERROR_KEY = -9
};

struct x70_wifi_scan_entry {
    unsigned char ssid[X70_WIFI_SSID_MAX];
    unsigned char ssid_length;
    unsigned char bssid[6];
    unsigned char channel;
    signed char signal;
    unsigned char security;
    unsigned char flags;            /* bit 4: WPS advertised. */
};

struct x70_wifi_lease {
    uint32_t address;               /* IPv4 host order. */
    uint32_t router;
    uint32_t mask;
    uint32_t dns[2];
    unsigned char bssid[6];
    unsigned char reserved[2];
};

struct x70_wifi_result {
    int event;
    int status;
    int signal;                     /* last station RSSI, if stock reported one. */
    const struct x70_wifi_scan_entry *scan;
    int scan_count;
    struct x70_wifi_lease lease;
};

typedef void (*x70_wifi_callback)(void *context,
                                  const struct x70_wifi_result *result);

/* Starts the stock station service. owner identifies the single task that
 * holds the link until x70_wifi_stop or x70_wifi_release. timeout_ms is zero
 * for no deadline. Returns zero when the request was submitted; the result
 * arrives through callback from x70_wifi_poll. */
int x70_wifi_start(void *owner, x70_wifi_callback callback, void *context,
                   uint32_t timeout_ms, uint32_t now_ms);

/* Requests an active wildcard scan and copies at most X70_WIFI_SCAN_MAX rows
 * from the supplicant BSS cache. The rows are ordered by descending signal. */
int x70_wifi_scan(void *owner, x70_wifi_callback callback, void *context,
                  uint32_t timeout_ms, uint32_t now_ms);

/* Submits one network to the stock station request path. security is one of
 * the X70_WIFI_* values; key is the WEP key or WPA/WPA2 passphrase/PSK. */
int x70_wifi_join(void *owner, const void *ssid, int ssid_length, int security,
                  const void *key, int key_length, x70_wifi_callback callback,
                  void *context, uint32_t timeout_ms, uint32_t now_ms);

/* Looks the SSID up in the card list and submits its saved credentials. */
int x70_wifi_join_saved(void *owner, const void *ssid, int ssid_length,
                        x70_wifi_callback callback, void *context,
                        uint32_t timeout_ms, uint32_t now_ms);

/* Disconnects the supplicant network but keeps the radio and station service
 * running. A ready, unconnected link returns X70_WIFI_OK without an event. */
int x70_wifi_leave(void *owner, x70_wifi_callback callback, void *context,
                   uint32_t timeout_ms, uint32_t now_ms);

/* Leaves the supplicant and tears down the stock station service, including
 * the driver stages. Releases the owner after the stock completion. */
int x70_wifi_stop(void *owner, x70_wifi_callback callback, void *context,
                  uint32_t timeout_ms, uint32_t now_ms);

/* Drives steps, deadlines and user callbacks. Returns 1 when a user callback
 * ran, 0 while the operation is still pending, or a negative status. */
int x70_wifi_poll(uint32_t now_ms);

/* Drops the owner without a stock request. Refused while an operation is in
 * flight. Use after a start timeout when the stock service did not respond. */
int x70_wifi_release(void *owner);

int x70_wifi_link_state(void);
/* Connected station only. 0 always awake, 1 maximum saving, 2 fast saving. */
int FM_Wifi_stationPower(unsigned profile);
void *x70_wifi_owner(void);

/* Saved networks. The document is read and written through the caller's file
 * callbacks; the path is X70_WIFI_NETWORKS_PATH. A missing read returns -2. */
struct x70_wifi_file {
    void *context;
    int (*read)(void *context, const char *path, char *buffer, int capacity);
    int (*write)(void *context, const char *path, const char *buffer,
                 int length);
};

struct x70_wifi_saved_network {
    unsigned char ssid[X70_WIFI_SSID_MAX];
    unsigned char ssid_length;
    unsigned char security;
    unsigned char key[X70_WIFI_KEY_MAX];
    unsigned char key_length;
};

int x70_wifi_networks_parse(const char *text, int length);
int x70_wifi_networks_format(char *buffer, int capacity);
int x70_wifi_networks_count(void);
const struct x70_wifi_saved_network *x70_wifi_networks_get(int index);
int x70_wifi_networks_find(const void *ssid, int ssid_length);
int x70_wifi_networks_put(const void *ssid, int ssid_length, int security,
                          const void *key, int key_length);
int x70_wifi_networks_remove(const void *ssid, int ssid_length);
void x70_wifi_networks_clear(void);
int x70_wifi_networks_load(const struct x70_wifi_file *file);
int x70_wifi_networks_save(const struct x70_wifi_file *file);

#endif
