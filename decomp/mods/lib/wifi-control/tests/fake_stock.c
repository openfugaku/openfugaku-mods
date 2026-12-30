#include <string.h>

#include "fake_stock.h"

struct x70_wifi_fake_state x70_wifi_fake;

void x70_wifi_fake_reset(void)
{
    memset(&x70_wifi_fake, 0, sizeof(x70_wifi_fake));
}

unsigned int x70_wifi_stock_key_refusals(void)
{
    return x70_wifi_fake.key_refusals;
}

int x70_wifi_stock_mode(void)
{
    return x70_wifi_fake.mode;
}

int x70_wifi_stock_initialize(void (*complete)(int))
{
    if (x70_wifi_fake.fail_next)
        return -1;
    ++x70_wifi_fake.init_calls;
    x70_wifi_fake.init_complete = complete;
    return 0;
}

int x70_wifi_stock_start_station(int (*complete)(int),
                                 int (*rssi)(struct x70_wifi_stock_peer *))
{
    if (x70_wifi_fake.fail_next)
        return -1;
    ++x70_wifi_fake.start_calls;
    x70_wifi_fake.start_complete = complete;
    x70_wifi_fake.rssi = rssi;
    return 0;
}

int x70_wifi_stock_scan(int (*complete)(void))
{
    if (x70_wifi_fake.fail_next)
        return -1;
    ++x70_wifi_fake.scan_calls;
    x70_wifi_fake.scan_complete = complete;
    return 0;
}

int x70_wifi_stock_station_request(int mode, const void *ssid, int ssid_length,
                                   int security, const void *key, int key_length,
                                   x70_wifi_stock_join_callback complete)
{
    if (x70_wifi_fake.fail_next)
        return -1;
    ++x70_wifi_fake.station_calls;
    x70_wifi_fake.station_mode = mode;
    x70_wifi_fake.station_ssid_length = ssid_length;
    x70_wifi_fake.station_security = security;
    x70_wifi_fake.station_key_length = key_length;
    if (ssid_length > 0)
        memcpy(x70_wifi_fake.station_ssid, ssid, (size_t)ssid_length);
    if (key_length > 0)
        memcpy(x70_wifi_fake.station_key, key, (size_t)key_length);
    x70_wifi_fake.join_complete = complete;
    return 0;
}

int x70_wifi_stock_stop(void (*complete)(int))
{
    if (x70_wifi_fake.fail_next)
        return -1;
    ++x70_wifi_fake.stop_calls;
    x70_wifi_fake.stop_complete = complete;
    return 0;
}

int x70_wifi_stock_read_scan(struct x70_wifi_stock_scan_entry *destination,
                             int capacity)
{
    int count = x70_wifi_fake.row_count;
    if (count > capacity)
        count = capacity;
    if (count > 0)
        memcpy(destination, x70_wifi_fake.rows,
               (size_t)count * sizeof(destination[0]));
    return count;
}

struct x70_wifi_stock_lease *x70_wifi_stock_lease(void)
{
    return x70_wifi_fake.lease_valid ? &x70_wifi_fake.lease : 0;
}

void x70_wifi_fake_complete_init(int status)
{
    if (x70_wifi_fake.init_complete != 0)
        x70_wifi_fake.init_complete(status);
}

void x70_wifi_fake_complete_start(int status)
{
    if (x70_wifi_fake.start_complete != 0)
        (void)x70_wifi_fake.start_complete(status);
}

void x70_wifi_fake_complete_scan(void)
{
    if (x70_wifi_fake.scan_complete != 0)
        (void)x70_wifi_fake.scan_complete();
}

void x70_wifi_fake_complete_join(int status, const unsigned char *address,
                                 unsigned int router, unsigned int host,
                                 unsigned int mask)
{
    if (x70_wifi_fake.join_complete != 0)
        (void)x70_wifi_fake.join_complete(status, address, router, host, mask);
}

void x70_wifi_fake_complete_stop(int status)
{
    if (x70_wifi_fake.stop_complete != 0)
        x70_wifi_fake.stop_complete(status);
}
