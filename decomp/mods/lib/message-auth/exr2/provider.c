#include "api.h"
#include "../include/fm_message_auth.h"

void hmac_sha256_vector(const unsigned char *key, size_t key_size, size_t count,
                        const unsigned char *parts[], const size_t sizes[], unsigned char *digest);

int FM_MessageAuth_sha256(const unsigned char key[32], size_t count,
                          const unsigned char *parts[], const size_t sizes[],
                          unsigned char digest[32])
{
    if (count > 5) return 0;
    hmac_sha256_vector(key, 32, count, parts, sizes, digest);
    return 1;
}
