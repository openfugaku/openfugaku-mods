/* SHA-256 for the OTA store through the PSA multi-part hash API. */
#include "x70_ota_store.h"

#include <string.h>

#include <psa/crypto.h>

struct psa_sha256 {
    psa_hash_operation_t operation;
};

static struct psa_sha256 sha;

static int sha_init(void *context)
{
    struct psa_sha256 *state = context;
    memset(&state->operation, 0, sizeof state->operation);
    return psa_hash_setup(&state->operation, PSA_ALG_SHA_256) == PSA_SUCCESS
               ? 0 : -1;
}

static int sha_update(void *context, const void *data, unsigned int length)
{
    struct psa_sha256 *state = context;
    return psa_hash_update(&state->operation, data, length) == PSA_SUCCESS
               ? 0 : -1;
}

static int sha_finish(void *context, unsigned char digest[32])
{
    struct psa_sha256 *state = context;
    size_t length = 0;
    psa_status_t status = psa_hash_finish(&state->operation, digest, 32,
                                          &length);
    return status == PSA_SUCCESS && length == 32 ? 0 : -1;
}

const struct x70_ota_sha256 x70_ota_update_sha256 = {
    .context = &sha,
    .init = sha_init,
    .update = sha_update,
    .finish = sha_finish
};
