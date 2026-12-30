#include "config.h"

#include <string.h>

#define FIRST_LINE "xh2-wifi-debug 1"
enum { SEEN_ENABLED = 1, SEEN_KEY = 2, SEEN_NETWORK = 4, SEEN_PASSPHRASE = 8, SEEN_PORT = 16, SEEN_IDLE = 32,
       SEEN_PAYLOAD = 64, SEEN_END = 128,
       SEEN_REQUIRED = SEEN_ENABLED | SEEN_KEY | SEEN_NETWORK | SEEN_PORT | SEEN_IDLE | SEEN_PAYLOAD | SEEN_END };

void FM_DebugConfig_reset(FM_DebugConfig *config)
{
    memset(config, 0, sizeof(*config));
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Bytes decoded, or -1. */
static int hex_bytes(const char *text, uint8_t *out, uint32_t capacity)
{
    uint32_t count = 0;
    for (; text[0]; text += 2) {
        const int high = hex_digit(text[0]), low = text[1] ? hex_digit(text[1]) : -1;
        if (high < 0 || low < 0 || count == capacity)
            return -1;
        out[count++] = (uint8_t)(high << 4 | low);
    }
    return (int)count;
}

static int number(const char *text, uint32_t limit, uint32_t *out)
{
    uint32_t value = 0;
    if (!*text)
        return -1;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9')
            return -1;
        value = value * 10u + (uint32_t)(*text - '0');
        if (value > limit)
            return -1;
    }
    *out = value;
    return 0;
}

static int choice(const char *value, const char *yes, const char *no)
{
    if (strcmp(value, yes) == 0)
        return 1;
    return strcmp(value, no) == 0 ? 0 : -1;
}

static int setting(FM_DebugConfig *config, const char *name, const char *value, uint32_t *seen)
{
    uint32_t bit = 0, parsed = 0;
    int result = -1;

    if (strcmp(name, "enabled") == 0) {
        bit = SEEN_ENABLED;
        result = choice(value, "yes", "no");
        config->network_on = result == 1;
    } else if (strcmp(name, "key") == 0) {
        bit = SEEN_KEY;
        result = hex_bytes(value, config->key, sizeof(config->key)) == (int)sizeof(config->key) ? 0 : -1;
    } else if (strcmp(name, "network") == 0) {
        bit = SEEN_NETWORK;
        result = hex_bytes(value, config->network.name, sizeof(config->network.name));
        config->network.name_bytes = result > 0 ? (uint32_t)result : 0;
        result = result > 0 ? 0 : -1;
    } else if (strcmp(name, "passphrase") == 0) {
        bit = SEEN_PASSPHRASE;
        result = hex_bytes(value, (uint8_t *)config->network.passphrase, FM_DEBUG_PASSPHRASE);
        for (int i = 0; i < result; ++i)
            if (config->network.passphrase[i] < ' ' || config->network.passphrase[i] > '~')
                result = -1;
        result = result >= 8 ? 0 : -1;
    } else if (strcmp(name, "port") == 0) {
        bit = SEEN_PORT;
        result = number(value, 65535u, &parsed) || parsed < 1024u ? -1 : 0;
        config->port = (uint16_t)parsed;
    } else if (strcmp(name, "idle-minutes") == 0) {
        bit = SEEN_IDLE;
        result = number(value, 1440u, &config->idle_minutes);
    } else if (strcmp(name, "payload") == 0) {
        bit = SEEN_PAYLOAD;
        result = choice(value, "on", "off");
        config->payload_on = result == 1;
    }
    if (result < 0 || (*seen & bit))
        return -1;
    *seen |= bit;
    return 0;
}

static int line(FM_DebugConfig *config, char *text, int first, uint32_t *seen)
{
    char *value = strstr(text, " = ");
    if (first)
        return strcmp(text, FIRST_LINE) == 0 ? 0 : -1;
    if (*seen & SEEN_END)
        return -1;
    if (strcmp(text, "end") == 0) {
        *seen |= SEEN_END;
        return 0;
    }
    if (!value)
        return -1;
    *value = 0;
    return setting(config, text, value + 3, seen);
}

int FM_DebugConfig_parse(FM_DebugConfig *config, const char *text, uint32_t bytes)
{
    char row[160];
    uint32_t length = 0, seen = 0;
    int first = 1, status = 0;

    FM_DebugConfig_reset(config);
    for (uint32_t i = 0; i < bytes && !status; ++i) {
        if (text[i] != '\n') {
            if (!text[i] || length == sizeof(row) - 1u)
                status = -1;
            else
                row[length++] = text[i];
            continue;
        }
        row[length] = 0;
        status = line(config, row, first, &seen);
        first = 0;
        length = 0;
    }
    memset(row, 0, sizeof(row));
    if (status || length || first || (seen & SEEN_REQUIRED) != SEEN_REQUIRED) {
        FM_DebugConfig_reset(config);
        return -1;
    }
    return 0;
}
