#include "fm_base64url.h"
#include <stdint.h>

void FM_Base64Url_encode(char *out, const void *data, size_t size)
{
    static const char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const uint8_t *in = data;
    uint32_t value = 0;
    unsigned int bits = 0;
    while (size--) {
        value = (value << 8) | *in++;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            *out++ = digits[(value >> bits) & 63];
        }
    }
    if (bits) *out++ = digits[(value << (6 - bits)) & 63];
    *out = 0;
}
