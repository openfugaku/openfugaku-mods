#include "fm_rec_pairing.h"
#include "fm_base64url.h"
#include <assert.h>
#include <string.h>

static struct FM_RecPairing pairing;
static char text[FM_REC_PAIRING_MAX + 2] = "FM1:";

static int decode(unsigned char *raw, unsigned int size)
{
    FM_Base64Url_encode(text + 4, raw, size);
    return FM_RecPairing_decode(&pairing, text, (unsigned int)strlen(text));
}

int main(void)
{
    unsigned char raw[129] = "\014Test Hotspot\010test1234";
    assert(!decode(raw, 54));
    memset(raw + 22, 0xfb, 32);
    assert(decode(raw, 54));
    assert(!strcmp(pairing.network, "Test Hotspot") && !strcmp(pairing.password, "test1234"));
    assert(!memcmp(pairing.key, raw + 22, 32));
    assert(!FM_RecPairing_decode(&pairing, text, 75));
    assert(!pairing.key[0]);
    text[10] = '=';
    assert(!FM_RecPairing_decode(&pairing, text, 76));
    raw[13] = 7;
    assert(!decode(raw, 54));
    raw[13] = 8;
    raw[2] = 0;
    assert(!decode(raw, 54));
    raw[2] = 0xc0;
    assert(!decode(raw, 54));
    raw[2] = 0xc3;
    raw[3] = 0xa9;
    assert(decode(raw, 54));
    raw[0] = 32;
    memset(raw + 1, 'S', 32);
    raw[33] = 63;
    memset(raw + 34, 'x', 95);
    assert(decode(raw, 129) && strlen(text) == FM_REC_PAIRING_MAX);
    assert(!FM_RecPairing_decode(&pairing, text, FM_REC_PAIRING_MAX + 1));
    raw[0] = 33;
    assert(!decode(raw, 129));
    return 0;
}
