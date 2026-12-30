#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "x70_wifi_control.h"
#include "x70_wifi_card.h"
#include "fake_stock.h"

extern void x70_wifi_test_reset(void);

static uint32_t ip(unsigned int first, unsigned int second,
                   unsigned int third, unsigned int fourth)
{
    return (first << 24) | (second << 16) | (third << 8) | fourth;
}

/* Little-endian memory holding four network-order address bytes. */
static uint32_t memory_ip(unsigned int first, unsigned int second,
                          unsigned int third, unsigned int fourth)
{
    return (fourth << 24) | (third << 16) | (second << 8) | first;
}

static int owner_a, owner_b;
static struct {
    int called;
    int event;
    int status;
    int signal;
    int scan_count;
    struct x70_wifi_scan_entry first;
    struct x70_wifi_lease lease;
} seen;

static void record(void *context, const struct x70_wifi_result *result)
{
    (void)context;
    memset(&seen, 0, sizeof(seen));
    seen.called = 1;
    seen.event = result->event;
    seen.status = result->status;
    seen.signal = result->signal;
    seen.scan_count = result->scan_count;
    if (result->scan != 0 && result->scan_count > 0)
        seen.first = result->scan[0];
    seen.lease = result->lease;
}

static void start_ready(void)
{
    x70_wifi_test_reset();
    x70_wifi_fake_reset();
    memset(&seen, 0, sizeof(seen));
    assert(x70_wifi_start(&owner_a, record, 0, 1000, 0) == X70_WIFI_OK);
    assert(x70_wifi_fake.init_calls == 1);
    x70_wifi_fake_complete_init(0);
    assert(x70_wifi_poll(1) == 0);
    assert(x70_wifi_fake.start_calls == 1);
    x70_wifi_fake_complete_start(0);
    assert(seen.called == 0);
    assert(x70_wifi_poll(2) == 1);
    assert(seen.event == X70_WIFI_EVENT_STARTED);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_READY);
    memset(&seen, 0, sizeof(seen));
}

static void test_start(void)
{
    x70_wifi_test_reset();
    x70_wifi_fake_reset();
    x70_wifi_fake.mode = 2;
    assert(x70_wifi_start(&owner_a, record, 0, 1000, 0) ==
           X70_WIFI_ERROR_STATE);
    x70_wifi_fake.mode = 3;
    assert(x70_wifi_start(&owner_a, record, 0, 1000, 0) ==
           X70_WIFI_ERROR_STATE);
    x70_wifi_fake.mode = 0;
    assert(x70_wifi_start(0, record, 0, 1000, 0) == X70_WIFI_ERROR_ARGUMENT);
    assert(x70_wifi_start(&owner_a, record, 0, 1000, 0) == X70_WIFI_OK);
    assert(x70_wifi_fake.init_calls == 1);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_STARTING);
    x70_wifi_fake_complete_init(0);
    assert(x70_wifi_poll(5) == 0);
    assert(x70_wifi_fake.start_calls == 1);
    x70_wifi_fake_complete_start(0);
    assert(x70_wifi_poll(6) == 1);
    assert(seen.event == X70_WIFI_EVENT_STARTED && seen.status == 0);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_READY);
    assert(x70_wifi_owner() == &owner_a);
    assert(x70_wifi_release(&owner_b) == X70_WIFI_ERROR_OWNER);
    assert(x70_wifi_release(&owner_a) == X70_WIFI_OK);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_IDLE);
    assert(x70_wifi_owner() == 0);
}

static void test_scan(void)
{
    start_ready();
    x70_wifi_fake.row_count = 3;
    memset(x70_wifi_fake.rows, 0, sizeof(x70_wifi_fake.rows));
    memcpy(x70_wifi_fake.rows[0].ssid, "Weak", 4);
    x70_wifi_fake.rows[0].ssid_length = 4;
    x70_wifi_fake.rows[0].frequency = 2437;
    x70_wifi_fake.rows[0].signal = -80;
    memcpy(x70_wifi_fake.rows[0].bssid, "\x02\x02\x03\x04\x05\x06", 6);
    /* Stock's NVRAM warning row: a name and no BSSID. */
    memcpy(x70_wifi_fake.rows[2].ssid, "NVRAM WARNING: Err = 0x10", 25);
    x70_wifi_fake.rows[2].ssid_length = 25;
    x70_wifi_fake.rows[2].frequency = 2412;
    x70_wifi_fake.rows[1].privacy = 1;
    memcpy(x70_wifi_fake.rows[1].ssid, "Strong", 6);
    x70_wifi_fake.rows[1].ssid_length = 6;
    x70_wifi_fake.rows[1].frequency = 2412;
    x70_wifi_fake.rows[1].signal = -40;
    x70_wifi_fake.rows[1].rsn_key_management = 1;
    memcpy(x70_wifi_fake.rows[1].bssid, "\x01\x02\x03\x04\x05\x06", 6);
    assert(x70_wifi_scan(&owner_a, record, 0, 1000, 10) == X70_WIFI_OK);
    assert(x70_wifi_fake.scan_calls == 1);
    x70_wifi_fake_complete_scan();
    assert(seen.called == 0);
    assert(x70_wifi_poll(11) == 1);
    assert(seen.event == X70_WIFI_EVENT_SCANNED && seen.status == 0);
    assert(seen.scan_count == 2);
    assert(seen.first.ssid_length == 6);
    assert(memcmp(seen.first.ssid, "Strong", 6) == 0);
    assert(seen.first.channel == 1);
    assert(seen.first.security == X70_WIFI_WPA2);
    assert(seen.first.signal == -40);
    assert(memcmp(seen.first.bssid, "\x01\x02\x03\x04\x05\x06", 6) == 0);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_READY);
}

static void test_channel_14(void)
{
    start_ready();
    x70_wifi_fake.row_count = 1;
    memset(x70_wifi_fake.rows, 0, sizeof(x70_wifi_fake.rows));
    memcpy(x70_wifi_fake.rows[0].ssid, "AP", 2);
    x70_wifi_fake.rows[0].ssid_length = 2;
    memcpy(x70_wifi_fake.rows[0].bssid, "\x02\x00\x00\x00\x00\x01", 6);
    x70_wifi_fake.rows[0].frequency = 2484;
    x70_wifi_fake.rows[0].signal = -50;
    assert(x70_wifi_scan(&owner_a, record, 0, 1000, 12) == X70_WIFI_OK);
    x70_wifi_fake_complete_scan();
    assert(x70_wifi_poll(13) == 1);
    assert(seen.first.channel == 14);
}

static void test_start_from_initialized_service(void)
{
    x70_wifi_test_reset();
    x70_wifi_fake_reset();
    x70_wifi_fake.mode = 1;
    assert(x70_wifi_start(&owner_a, record, 0, 1000, 0) == X70_WIFI_OK);
    assert(x70_wifi_fake.init_calls == 0);
    assert(x70_wifi_poll(1) == 0);
    assert(x70_wifi_fake.start_calls == 1);
    x70_wifi_fake_complete_start(0);
    assert(x70_wifi_poll(2) == 1);
    assert(seen.event == X70_WIFI_EVENT_STARTED);
}

static void test_join_and_leave(void)
{
    static const unsigned char address[6] = {9, 8, 7, 6, 5, 4};
    start_ready();
    assert(x70_wifi_join(&owner_a, "Home", 4, X70_WIFI_WPA2,
                         "password123", 11, record, 0, 1000, 20) ==
           X70_WIFI_OK);
    assert(x70_wifi_fake.station_calls == 1);
    assert(x70_wifi_fake.station_mode == 0);
    assert(x70_wifi_fake.station_ssid_length == 4);
    assert(memcmp(x70_wifi_fake.station_ssid, "Home", 4) == 0);
    assert(x70_wifi_fake.station_security == X70_WIFI_WPA2);
    assert(x70_wifi_fake.station_key_length == 11);
    assert(memcmp(x70_wifi_fake.station_key, "password123", 11) == 0);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_JOINING);

    {
        struct x70_wifi_stock_peer peer;
        memset(&peer, 0, sizeof(peer));
        peer.active = 1;
        peer.signal = 110;
        assert(x70_wifi_fake.rssi != 0);
        assert(x70_wifi_fake.rssi(&peer) == 0);
        peer.active = 0;
        peer.signal = 0;
        assert(x70_wifi_fake.rssi(&peer) == 0);
    }

    x70_wifi_fake.lease_valid = 1;
    x70_wifi_fake.lease.dns[0] = memory_ip(192, 168, 1, 1);
    x70_wifi_fake.lease.dns[1] = memory_ip(192, 168, 1, 2);
    x70_wifi_fake_complete_join(0, address, ip(10, 0, 0, 1),
                                ip(192, 168, 1, 100), ip(255, 255, 255, 0));
    assert(seen.called == 0);
    assert(x70_wifi_poll(21) == 1);
    assert(seen.event == X70_WIFI_EVENT_JOINED && seen.status == 0);
    assert(seen.signal == -55);
    assert(seen.lease.address == ip(192, 168, 1, 100));
    assert(seen.lease.router == ip(10, 0, 0, 1));
    assert(seen.lease.mask == ip(255, 255, 255, 0));
    assert(seen.lease.dns[0] == ip(192, 168, 1, 1));
    assert(seen.lease.dns[1] == ip(192, 168, 1, 2));
    assert(memcmp(seen.lease.bssid, address, 6) == 0);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_CONNECTED);

    assert(x70_wifi_scan(&owner_a, record, 0, 1000, 22) == X70_WIFI_OK);
    x70_wifi_fake_complete_scan();
    assert(x70_wifi_poll(22) == 1);
    assert(seen.event == X70_WIFI_EVENT_SCANNED);
    assert(seen.signal == -55);

    assert(x70_wifi_leave(&owner_a, record, 0, 1000, 23) == X70_WIFI_OK);
    assert(x70_wifi_fake.station_calls == 2);
    assert(x70_wifi_fake.station_mode == 1);
    x70_wifi_fake_complete_join(1, 0, 0, 0, 0);
    assert(x70_wifi_poll(24) == 1);
    assert(seen.event == X70_WIFI_EVENT_LEFT);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_READY);
}

static void test_join_failure(void)
{
    static const unsigned char address[6] = {1, 1, 1, 1, 1, 1};
    start_ready();
    assert(x70_wifi_join(&owner_a, "Home", 4, X70_WIFI_OPEN, "x", 1,
                         record, 0, 1000, 30) == X70_WIFI_ERROR_ARGUMENT);
    assert(x70_wifi_join(&owner_a, "Home", 4, X70_WIFI_OPEN, 0, 0, record,
                         0, 1000, 30) == X70_WIFI_OK);
    x70_wifi_fake_complete_join(1, address, 0, 0, 0);
    assert(x70_wifi_poll(31) == 1);
    assert(seen.event == X70_WIFI_EVENT_FAILED);
    assert(seen.status == X70_WIFI_ERROR_STOCK);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_READY);
}

static void test_key_refused(void)
{
    start_ready();
    x70_wifi_fake.key_refusals = 3; /* earlier networks' refusals */
    assert(x70_wifi_join(&owner_a, "Home", 4, X70_WIFI_WPA2, "wrongpass", 9,
                         record, 0, 60000, 30) == X70_WIFI_OK);
    assert(x70_wifi_poll(31) == 0);
    ++x70_wifi_fake.key_refusals;
    assert(x70_wifi_poll(32) == 1);
    assert(seen.event == X70_WIFI_EVENT_FAILED);
    assert(seen.status == X70_WIFI_ERROR_KEY);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_READY);
    assert(x70_wifi_fake.station_calls == 2);
    assert(x70_wifi_fake.station_mode == 1);
}

static void test_timeout(void)
{
    start_ready();
    assert(x70_wifi_join(&owner_a, "Home", 4, X70_WIFI_OPEN, 0, 0, record,
                         0, 1000, 100) == X70_WIFI_OK);
    assert(x70_wifi_poll(1099) == 0);
    assert(x70_wifi_poll(1100) == 1);
    assert(seen.event == X70_WIFI_EVENT_TIMEOUT);
    assert(seen.status == X70_WIFI_ERROR_TIMEOUT);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_READY);
    assert(x70_wifi_fake.station_calls == 2);
    assert(x70_wifi_fake.station_mode == 1);
}

static void test_stop_and_owner(void)
{
    start_ready();
    assert(x70_wifi_start(&owner_b, record, 0, 1000, 10) ==
           X70_WIFI_ERROR_OWNER);
    assert(x70_wifi_scan(&owner_b, record, 0, 1000, 10) ==
           X70_WIFI_ERROR_OWNER);
    assert(x70_wifi_scan(&owner_a, record, 0, 1000, 10) == X70_WIFI_OK);
    assert(x70_wifi_stop(&owner_a, record, 0, 1000, 11) ==
           X70_WIFI_ERROR_BUSY);
    x70_wifi_fake_complete_scan();
    assert(x70_wifi_poll(12) == 1);
    assert(x70_wifi_stop(&owner_a, record, 0, 1000, 13) == X70_WIFI_OK);
    assert(x70_wifi_fake.stop_calls == 1);
    x70_wifi_fake_complete_stop(0);
    assert(x70_wifi_poll(14) == 1);
    assert(seen.event == X70_WIFI_EVENT_STOPPED);
    assert(x70_wifi_link_state() == X70_WIFI_LINK_IDLE);
    assert(x70_wifi_owner() == 0);
    assert(x70_wifi_stop(&owner_a, record, 0, 1000, 15) ==
           X70_WIFI_ERROR_OWNER);
}

static char file_text[X70_WIFI_NETWORKS_TEXT_MAX];
static int file_length = -1;

static int fake_read(void *context, const char *path, char *buffer, int capacity)
{
    (void)context;
    assert(strcmp(path, X70_WIFI_NETWORKS_PATH) == 0);
    if (file_length < 0)
        return -2;
    assert(file_length <= capacity);
    memcpy(buffer, file_text, (size_t)file_length);
    return file_length;
}

static int fake_write(void *context, const char *path, const char *buffer,
                      int length)
{
    (void)context;
    assert(strcmp(path, X70_WIFI_NETWORKS_PATH) == 0);
    assert(length < (int)sizeof(file_text));
    memcpy(file_text, buffer, (size_t)length);
    file_text[length] = 0;
    file_length = length;
    return 0;
}

static void test_networks(void)
{
    struct x70_wifi_file file;
    const struct x70_wifi_saved_network *network;
    const char *malformed =
        "{\"version\":1,\"networks\":[{\"ssid\":\"x\","
        "\"security\":\"wpa2\",\"passphrase\":\"short\"}]}";
    x70_wifi_networks_clear();
    file_length = -1;
    assert(x70_wifi_networks_put("Home", 4, X70_WIFI_WPA2, "password123",
                                 11) == 0);
    assert(x70_wifi_networks_put("Cafe", 4, X70_WIFI_OPEN, 0, 0) == 1);
    assert(x70_wifi_networks_count() == 2);
    assert(x70_wifi_networks_put("Home", 4, X70_WIFI_WPA, "newpass88", 9) ==
           0);
    assert(x70_wifi_networks_count() == 2);
    network = x70_wifi_networks_get(0);
    assert(network != 0 && network->security == X70_WIFI_WPA);
    assert(x70_wifi_networks_find("Cafe", 4) == 1);

    assert(x70_wifi_networks_format(file_text, sizeof(file_text)) > 0);
    assert(strstr(file_text, "\"ssid\": \"Home\"") != 0);
    assert(strstr(file_text, "\"security\": \"wpa\"") != 0);
    assert(strstr(file_text, "\"passphrase\": \"newpass88\"") != 0);

    assert(x70_wifi_networks_parse(file_text, (int)strlen(file_text)) ==
           X70_WIFI_OK);
    assert(x70_wifi_networks_count() == 2);
    network = x70_wifi_networks_get(0);
    assert(network != 0 && network->key_length == 9);
    assert(memcmp(network->key, "newpass88", 9) == 0);

    assert(x70_wifi_networks_parse(malformed, (int)strlen(malformed)) ==
           X70_WIFI_ERROR_FORMAT);
    assert(x70_wifi_networks_count() == 2);

    assert(x70_wifi_networks_remove("Cafe", 4) == X70_WIFI_OK);
    assert(x70_wifi_networks_count() == 1);
    file.context = 0;
    file.read = fake_read;
    file.write = fake_write;
    assert(x70_wifi_networks_save(&file) == X70_WIFI_OK);
    assert(file_length > 0);
    x70_wifi_networks_clear();
    assert(x70_wifi_networks_count() == 0);
    assert(x70_wifi_networks_load(&file) == X70_WIFI_OK);
    assert(x70_wifi_networks_count() == 1);
    assert(x70_wifi_networks_find("Home", 4) == 0);

    file_length = -1;
    assert(x70_wifi_networks_load(&file) == X70_WIFI_OK);
    assert(x70_wifi_networks_count() == 0);
}

static void test_saved_join(void)
{
    start_ready();
    x70_wifi_networks_clear();
    assert(x70_wifi_networks_put("Home", 4, X70_WIFI_WPA2, "password123",
                                 11) == 0);
    assert(x70_wifi_join_saved(&owner_a, "Home", 4, record, 0, 1000, 40) ==
           X70_WIFI_OK);
    assert(x70_wifi_fake.station_calls == 1);
    assert(x70_wifi_fake.station_mode == 0);
    assert(x70_wifi_fake.station_ssid_length == 4);
    assert(memcmp(x70_wifi_fake.station_ssid, "Home", 4) == 0);
    assert(x70_wifi_fake.station_security == X70_WIFI_WPA2);
    assert(x70_wifi_fake.station_key_length == 11);
    assert(memcmp(x70_wifi_fake.station_key, "password123", 11) == 0);
    x70_wifi_networks_clear();
}

extern FM_CardioMedium x70_wifi_fake_sd_card;

static void test_card_missing_networks(void)
{
    struct x70_wifi_networks_card card;
    memset(&card, 0, sizeof(card));
    x70_wifi_networks_clear();
    assert(x70_wifi_networks_put("Home", 4, X70_WIFI_OPEN, 0, 0) == 0);
    assert(x70_wifi_networks_card_load(&card) == X70_WIFI_OK);
    assert(x70_wifi_networks_card_poll(&card) == 1);
    assert(card.state == 3);
    assert(x70_wifi_networks_count() == 0);
    /* The list read from one SD card is not saved over another's. */
    assert(x70_wifi_networks_card_save(&card) == X70_WIFI_OK);
    assert(x70_wifi_networks_card_poll(&card) == 1);
    ++x70_wifi_fake_sd_card;
    card.state = 0;
    assert(x70_wifi_networks_card_save(&card) == X70_WIFI_OK);
    assert(x70_wifi_networks_card_poll(&card) == X70_WIFI_ERROR_STOCK);
}

int main(void)
{
    test_start();
    test_start_from_initialized_service();
    test_scan();
    test_channel_14();
    test_join_and_leave();
    test_join_failure();
    test_key_refused();
    test_timeout();
    test_stop_and_owner();
    test_networks();
    test_saved_join();
    test_card_missing_networks();
    puts("wifi-control host checks passed");
    return 0;
}
