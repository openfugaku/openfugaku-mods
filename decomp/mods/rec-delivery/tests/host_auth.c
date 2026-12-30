/* Host peer only. The camera calls the stock wireless firmware. */
#include "fm_entropy.h"
#include "fm_message_auth.h"
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <limits.h>
#include <string.h>

int FM_Entropy_fill(void *buffer, size_t length)
{
    return length <= INT_MAX && RAND_bytes(buffer, (int)length) == 1;
}

int FM_MessageAuth_sha256(const unsigned char key[32], size_t count,
                          const unsigned char *parts[], const size_t sizes[],
                          unsigned char digest[32])
{
    /* Only control records may reach this function. */
    unsigned char message[160];
    size_t length = 0;
    if (count > 5) return 0;
    for (size_t i = 0; i < count; ++i) {
        if (sizes[i] > sizeof message - length) return 0;
        memcpy(message + length, parts[i], sizes[i]);
        length += sizes[i];
    }
    return HMAC(EVP_sha256(), key, 32, message, length, digest, NULL) != NULL;
}
