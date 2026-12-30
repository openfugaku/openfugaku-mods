#ifndef X70_WIFI_STOCK_H
#define X70_WIFI_STOCK_H

#include <stdint.h>

/* struct network_sub_peer, 20 bytes. */
struct x70_wifi_stock_peer {
    unsigned char address[6];
    unsigned char reserved06[2];
    unsigned int active;
    unsigned int signal_band;
    unsigned char signal;
    unsigned char reserved11[3];
};

/* struct X70WirelessScanResult and X70WirelessScanResults, copied from the
 * supplicant BSS cache by x70_get_wireless_scan_results. */
struct x70_wifi_stock_scan_entry {
    unsigned int flags;
    unsigned char bssid[6];
    unsigned char ssid[32];
    unsigned char ssid_length;
    unsigned char reserved2b;
    int frequency;
    unsigned short mode;
    unsigned short reserved32;
    int signal;
    unsigned char privacy;
    unsigned char wpa_key_management;
    unsigned char rsn_key_management;
    unsigned char wps;
    unsigned char wpa_cipher;
    unsigned char rsn_cipher;
    unsigned char reserved3e[2];
};

struct x70_wifi_stock_scan_results {
    unsigned int count;
    struct x70_wifi_stock_scan_entry **rows;
};

/* The stock station request completion signature: status, BSSID, router,
 * host address, mask. IPv4 values are host order. */
typedef int (*x70_wifi_stock_join_callback)(int, const unsigned char *,
                                           unsigned int, unsigned int,
                                           unsigned int);

/* The station service mode word (x70_network_sub.mode). */
int x70_wifi_stock_mode(void);

int x70_wifi_stock_initialize(void (*complete)(int));
int x70_wifi_stock_start_station(int (*complete)(int),
                                 int (*rssi)(struct x70_wifi_stock_peer *));
int x70_wifi_stock_scan(int (*complete)(void));
int x70_wifi_stock_station_request(int mode, const void *ssid, int ssid_length,
                                   int security, const void *key, int key_length,
                                   x70_wifi_stock_join_callback complete);
int x70_wifi_stock_stop(void (*complete)(int));
/* How often a network has refused the key since boot (wifi-events). */
unsigned int x70_wifi_stock_key_refusals(void);

/* Copies the supplicant rows (already sorted by x70_network_copy_scan_rows'
 * own use is not required; the portable layer sorts). Returns the count. */
int x70_wifi_stock_read_scan(struct x70_wifi_stock_scan_entry *destination,
                             int capacity);

/* Lease view returned by x70_get_channel_lease. The first word is the offered
 * address, then the two DNS servers, then the binding address, mask and
 * previous route (router). Pointers precede the view in the stock lease. */
struct x70_wifi_stock_lease {
    unsigned int address;
    unsigned int dns[2];
    unsigned int binding_address;
    unsigned int mask;
    unsigned int router;
};

struct x70_wifi_stock_lease *x70_wifi_stock_lease(void);

#endif
