#include "fm_rec_pairing.h"
#include "fm_base64url.h"
#include <string.h>

/* Only display valid UTF-8. Reject ASCII and C1 controls, surrogates,
 * direction overrides and line separators in the consent prompt. */
static int network_name(const unsigned char *p, unsigned int length)
{
    const unsigned char *end = p + length;
    while (p < end) {
        unsigned int c = *p++, n, min;
        if (c < 128) {
            if (c < 32 || c == 127) return 0;
            continue;
        }
        if (c < 194 || c > 244) return 0;
        if (c < 224) { n = 1; min = 128; c &= 31; }
        else if (c < 240) { n = 2; min = 2048; c &= 15; }
        else { n = 3; min = 65536; c &= 7; }
        while (n--) {
            if (p == end || (*p & 192) != 128) return 0;
            c = (c << 6) | (*p++ & 63);
        }
        if (c < min || c < 160 || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff) ||
            (c >= 0x2028 && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) return 0;
    }
    return 1;
}

int FM_RecPairing_decode(struct FM_RecPairing *out, const void *code, unsigned int length)
{
    unsigned char raw[129];
    unsigned int ssid, password;
    int bytes, ok = 0;
    memset(out, 0, sizeof *out);
    if (length < 4 || length > FM_REC_PAIRING_MAX || memcmp(code, "FM1:", 4)) return 0;
    bytes = FM_Base64Url_decode(raw, sizeof raw, (const char *)code + 4, length - 4);
    if (bytes < 43) goto done;
    ssid = raw[0];
    if (!ssid || ssid > 32 || !network_name(raw + 1, ssid)) goto done;
    password = raw[ssid + 1];
    if (password < 8 || password > 63 || (unsigned int)bytes != ssid + password + 34) goto done;
    for (unsigned int i = 0; i < password; ++i) {
        unsigned char c = raw[ssid + 2 + i];
        if (c < 32 || c > 126) goto done;
    }
    if (!memcmp(raw + bytes - 32, (unsigned char[32]){0}, 32)) goto done;
    memcpy(out->key, raw + bytes - 32, 32);
    memcpy(out->network, raw + 1, ssid);
    memcpy(out->password, raw + ssid + 2, password);
    ok = 1;
done:
    for (unsigned int i = 0; i < sizeof raw; ++i) ((volatile unsigned char *)raw)[i] = 0;
    return ok;
}
