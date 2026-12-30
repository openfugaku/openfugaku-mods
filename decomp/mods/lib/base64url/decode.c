#include "fm_base64url.h"
#include <limits.h>
#include <stdint.h>

static int digit(uint8_t c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '-') return 62;
    if (c == '_') return 63;
    return -1;
}

int FM_Base64Url_decode(void *out, size_t capacity, const void *text, size_t size)
{
    if (size % 4 == 1)
        return -1;
    size_t decoded = size / 4 * 3 + size % 4 * 3 / 4;
    if (decoded > capacity || decoded > INT_MAX)
        return -1;

    const uint8_t *in = text;
    uint8_t *bytes = out;
    uint32_t value = 0;
    unsigned int bits = 0;
    size_t i;
    for (i = 0; i < size; ++i) {
        int next = digit(in[i]);
        if (next < 0)
            return -1;
        value = (value << 6) | (unsigned int)next;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            *bytes++ = (uint8_t)(value >> bits);
        }
    }

    return (value & ((1u << bits) - 1)) ? -1 : (int)decoded;
}
