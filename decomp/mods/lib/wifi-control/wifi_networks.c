/* FUJIMOD/NETWORKS.JSN: the mod-owned station credential list. The stock
 * ten-record access-point backup is not read or written. */
#include <stdint.h>
#include <string.h>

#include "x70_wifi_control.h"
#include "x70_ota_documents.h"

static struct x70_wifi_saved_network networks[X70_WIFI_NETWORK_MAX];
static int network_count;
static volatile int networks_locked;
static char load_text[X70_WIFI_NETWORKS_TEXT_MAX];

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

static int same_bytes(const void *left, const void *right, int length)
{
    const unsigned char *a = left;
    const unsigned char *b = right;
    int index;
    for (index = 0; index < length; ++index)
        if (a[index] != b[index])
            return 0;
    return 1;
}

static int saved_security(ota_networks_networks_item_security_t security)
{
    switch (security) {
    case OTA_NETWORKS_NETWORKS_ITEM_SECURITY_OPEN: return X70_WIFI_OPEN;
    case OTA_NETWORKS_NETWORKS_ITEM_SECURITY_WEP: return X70_WIFI_WEP;
    case OTA_NETWORKS_NETWORKS_ITEM_SECURITY_WPA: return X70_WIFI_WPA;
    case OTA_NETWORKS_NETWORKS_ITEM_SECURITY_WPA_2: return X70_WIFI_WPA2;
    default: return -1;
    }
}

static ota_networks_networks_item_security_t generated_security(int security)
{
    switch (security) {
    case X70_WIFI_OPEN: return OTA_NETWORKS_NETWORKS_ITEM_SECURITY_OPEN;
    case X70_WIFI_WEP: return OTA_NETWORKS_NETWORKS_ITEM_SECURITY_WEP;
    case X70_WIFI_WPA: return OTA_NETWORKS_NETWORKS_ITEM_SECURITY_WPA;
    case X70_WIFI_WPA2: return OTA_NETWORKS_NETWORKS_ITEM_SECURITY_WPA_2;
    default: return OTA_NETWORKS_NETWORKS_ITEM_SECURITY_UNSET;
    }
}

static int hex_digits(const void *data, int length)
{
    const unsigned char *bytes = data;
    int index;
    for (index = 0; index < length; ++index) {
        unsigned char value = bytes[index];
        if (!((value >= '0' && value <= '9') ||
              (value >= 'a' && value <= 'f') ||
              (value >= 'A' && value <= 'F')))
            return 0;
    }
    return 1;
}

static int valid_security_key(int security, const void *key, int key_length)
{
    if (security == X70_WIFI_OPEN)
        return key_length == 0;
    if (security == X70_WIFI_WEP) {
        if (key_length == 0 || key_length == 5 || key_length == 13)
            return 1;
        return (key_length == 10 || key_length == 26) && hex_digits(key, key_length);
    }
    if (security == X70_WIFI_WPA || security == X70_WIFI_WPA2) {
        if (key_length >= 8 && key_length <= 63)
            return 1;
        return key_length == 64 && hex_digits(key, key_length);
    }
    return 0;
}

static int find_in(const struct x70_wifi_saved_network *list, int count,
                   const void *ssid, int ssid_length)
{
    int index;
    if (ssid == 0 || ssid_length < 1 || ssid_length > X70_WIFI_SSID_MAX)
        return -1;
    for (index = 0; index < count; ++index)
        if (list[index].ssid_length == (unsigned char)ssid_length &&
            same_bytes(list[index].ssid, ssid, ssid_length))
            return index;
    return -1;
}

static int put_in(struct x70_wifi_saved_network *list, int *count,
                  const void *ssid, int ssid_length, int security,
                  const void *key, int key_length)
{
    int index;
    struct x70_wifi_saved_network *entry;
    if (ssid == 0 || ssid_length < 1 || ssid_length > X70_WIFI_SSID_MAX)
        return X70_WIFI_ERROR_ARGUMENT;
    if (security < X70_WIFI_OPEN || security > X70_WIFI_WPA2)
        return X70_WIFI_ERROR_ARGUMENT;
    if (key_length < 0 || key_length > X70_WIFI_KEY_MAX)
        return X70_WIFI_ERROR_ARGUMENT;
    if (key_length != 0 && key == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    if (!valid_security_key(security, key, key_length))
        return X70_WIFI_ERROR_ARGUMENT;
    index = find_in(list, *count, ssid, ssid_length);
    if (index < 0) {
        if (*count >= X70_WIFI_NETWORK_MAX)
            return X70_WIFI_ERROR_SPACE;
        index = (*count)++;
    }
    entry = &list[index];
    zero_bytes(entry, sizeof(*entry));
    copy_bytes(entry->ssid, ssid, ssid_length);
    entry->ssid_length = (unsigned char)ssid_length;
    entry->security = (unsigned char)security;
    if (key_length != 0)
        copy_bytes(entry->key, key, key_length);
    entry->key_length = (unsigned char)key_length;
    return index;
}

int x70_wifi_networks_parse(const char *text, int length)
{
    struct x70_wifi_saved_network parsed[X70_WIFI_NETWORK_MAX];
    ota_networks_t document;
    int parsed_count = 0;
    int index;

    if (text == 0 || length <= 0)
        return X70_WIFI_ERROR_FORMAT;
    if (!x70_json_lock(&networks_locked))
        return X70_WIFI_ERROR_BUSY;
    if (json_parse_ota_networks_with_len(text, (size_t)length, &document)) {
        x70_json_unlock(&networks_locked);
        return X70_WIFI_ERROR_FORMAT;
    }
    if (document.version != 1 || document.networks.n > X70_WIFI_NETWORK_MAX) {
        x70_json_unlock(&networks_locked);
        return X70_WIFI_ERROR_FORMAT;
    }
    for (index = 0; index < (int)document.networks.n; ++index) {
        const ota_networks_networks_item_t *item =
            &document.networks.items[index];
        int ssid_length = (int)strlen(item->ssid);
        int key_length = (int)strlen(item->passphrase);
        int security = saved_security(item->security);
        if (security < X70_WIFI_OPEN
                || ssid_length < 1 || ssid_length > X70_WIFI_SSID_MAX
                || key_length > X70_WIFI_KEY_MAX
                || !valid_security_key(security, item->passphrase, key_length)
                || put_in(parsed, &parsed_count, item->ssid, ssid_length,
                          security, item->passphrase, key_length) < 0) {
            x70_json_unlock(&networks_locked);
            return X70_WIFI_ERROR_FORMAT;
        }
    }
    zero_bytes(networks, sizeof(networks));
    for (index = 0; index < parsed_count; ++index)
        networks[index] = parsed[index];
    network_count = parsed_count;
    x70_json_unlock(&networks_locked);
    return X70_WIFI_OK;
}

int x70_wifi_networks_format(char *buffer, int capacity)
{
    ota_networks_t document;
    int index;
    if (buffer == 0 || capacity <= 0)
        return X70_WIFI_ERROR_ARGUMENT;
    memset(&document, 0, sizeof document);
    document.version = 1;
    document.networks.n = (unsigned int)network_count;
    for (index = 0; index < network_count; ++index) {
        const struct x70_wifi_saved_network *network = &networks[index];
        ota_networks_networks_item_t *item =
            &document.networks.items[index];
        copy_bytes(item->ssid, network->ssid, network->ssid_length);
        item->security = generated_security(network->security);
        if (network->key_length != 0)
            copy_bytes(item->passphrase, network->key, network->key_length);
    }
    return json_write_ota_networks(&document, buffer, capacity);
}

int x70_wifi_networks_count(void)
{
    return network_count;
}

const struct x70_wifi_saved_network *x70_wifi_networks_get(int index)
{
    if (index < 0 || index >= network_count)
        return 0;
    return &networks[index];
}

int x70_wifi_networks_find(const void *ssid, int ssid_length)
{
    return find_in(networks, network_count, ssid, ssid_length);
}

int x70_wifi_networks_put(const void *ssid, int ssid_length, int security,
                          const void *key, int key_length)
{
    return put_in(networks, &network_count, ssid, ssid_length, security, key,
                  key_length);
}

int x70_wifi_networks_remove(const void *ssid, int ssid_length)
{
    int index = find_in(networks, network_count, ssid, ssid_length);
    int other;
    if (index < 0)
        return X70_WIFI_ERROR_ARGUMENT;
    for (other = index; other + 1 < network_count; ++other)
        networks[other] = networks[other + 1];
    --network_count;
    zero_bytes(&networks[network_count], sizeof(networks[network_count]));
    return X70_WIFI_OK;
}

void x70_wifi_networks_clear(void)
{
    zero_bytes(networks, sizeof(networks));
    network_count = 0;
}

int x70_wifi_networks_load(const struct x70_wifi_file *file)
{
    int length;
    if (file == 0 || file->read == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    length = file->read(file->context, X70_WIFI_NETWORKS_PATH, load_text,
                        sizeof(load_text));
    if (length == -2) {
        x70_wifi_networks_clear();
        return X70_WIFI_OK;
    }
    if (length <= 0)
        return X70_WIFI_ERROR_FORMAT;
    return x70_wifi_networks_parse(load_text, length);
}

int x70_wifi_networks_save(const struct x70_wifi_file *file)
{
    int length;
    if (file == 0 || file->write == 0)
        return X70_WIFI_ERROR_ARGUMENT;
    length = x70_wifi_networks_format(load_text, sizeof(load_text));
    if (length < 0)
        return length;
    return file->write(file->context, X70_WIFI_NETWORKS_PATH, load_text,
                       length) == 0 ? X70_WIFI_OK : X70_WIFI_ERROR_FORMAT;
}
