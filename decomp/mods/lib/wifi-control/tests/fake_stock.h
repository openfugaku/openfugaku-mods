#ifndef X70_WIFI_FAKE_STOCK_H
#define X70_WIFI_FAKE_STOCK_H

#include "../private/x70_wifi_stock.h"

struct x70_wifi_fake_state {
    int mode;
    int init_calls;
    int start_calls;
    int scan_calls;
    int station_calls;
    int stop_calls;
    int fail_next;
    void (*init_complete)(int);
    int (*start_complete)(int);
    int (*rssi)(struct x70_wifi_stock_peer *);
    int (*scan_complete)(void);
    x70_wifi_stock_join_callback join_complete;
    void (*stop_complete)(int);

    int station_mode;
    unsigned char station_ssid[32];
    int station_ssid_length;
    int station_security;
    unsigned char station_key[64];
    int station_key_length;

    struct x70_wifi_stock_scan_entry rows[32];
    int row_count;
    struct x70_wifi_stock_lease lease;
    int lease_valid;
    unsigned int key_refusals;
};

extern struct x70_wifi_fake_state x70_wifi_fake;

void x70_wifi_fake_reset(void);
void x70_wifi_fake_complete_init(int status);
void x70_wifi_fake_complete_start(int status);
void x70_wifi_fake_complete_scan(void);
void x70_wifi_fake_complete_join(int status, const unsigned char *address,
                                 unsigned int router, unsigned int host,
                                 unsigned int mask);
void x70_wifi_fake_complete_stop(int status);

#endif
