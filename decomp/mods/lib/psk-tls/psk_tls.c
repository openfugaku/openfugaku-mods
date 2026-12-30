#include "fm_psk_tls.h"

#include "mbedtls/entropy.h"
#include "mbedtls/memory_buffer_alloc.h"
#include "mbedtls/platform.h"
#include "mbedtls/sha256.h"
#include "mbedtls/ssl.h"
#include "psa/crypto.h"

static struct {
    FM_PskTlsConfig config;
    FM_PskTlsIo io;
    mbedtls_ssl_config tls_config;
    mbedtls_ssl_context tls;
    int last_error;
} session;

int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen)
{
    (void)data;
    *olen = 0;
    if (!session.config.entropy || session.config.entropy(session.config.context, output, (uint32_t)len))
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    *olen = len;
    return 0;
}

void *FM_PskTls_noAllocation(size_t count, size_t bytes)
{
    (void)count;
    (void)bytes;
    return 0;
}

void FM_PskTls_noRelease(void *memory)
{
    (void)memory;
}

int FM_PskTls_noText(char *text, size_t bytes, const char *format, ...)
{
    (void)text;
    (void)bytes;
    (void)format;
    return -1;
}

/* The allocator calls this when its pool is damaged and expects no return. */
void FM_PskTls_exit(int status)
{
    (void)status;
    for (;;)
        session.config.halt(session.config.context);
}

static int random_bytes(void *context, unsigned char *out, size_t bytes)
{
    (void)context;
    return psa_generate_random(out, bytes) == PSA_SUCCESS ? 0 : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int io_result(int moved, int again)
{
    if (moved > 0)
        return moved;
    return moved == FM_PSK_TLS_AGAIN ? again : MBEDTLS_ERR_SSL_CONN_EOF;
}

static int io_send(void *context, const unsigned char *data, size_t bytes)
{
    (void)context;
    return io_result(session.io.send(session.io.context, data, (uint32_t)bytes), MBEDTLS_ERR_SSL_WANT_WRITE);
}

static int io_receive(void *context, unsigned char *data, size_t bytes)
{
    (void)context;
    return io_result(session.io.receive(session.io.context, data, (uint32_t)bytes), MBEDTLS_ERR_SSL_WANT_READ);
}

static int outcome(int status)
{
    if (status >= 0)
        return status;
    if (status == MBEDTLS_ERR_SSL_WANT_READ || status == MBEDTLS_ERR_SSL_WANT_WRITE)
        return FM_PSK_TLS_AGAIN;
    session.last_error = status;
    if (status == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || status == MBEDTLS_ERR_SSL_CONN_EOF)
        return FM_PSK_TLS_CLOSED;
    return FM_PSK_TLS_FAILED;
}

int FM_PskTls_start(void *memory, uint32_t bytes, const FM_PskTlsConfig *config)
{
    static const uint16_t groups[] = {MBEDTLS_SSL_IANA_TLS_GROUP_X25519, MBEDTLS_SSL_IANA_TLS_GROUP_NONE};
    static const int suites[] = {MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256, 0};
    mbedtls_ssl_config *tls = &session.tls_config;
    uint32_t identity = 0;
    int status;

    session.config = *config;
    while (config->identity[identity])
        ++identity;
    mbedtls_memory_buffer_alloc_init(memory, bytes);
    if (psa_crypto_init() != PSA_SUCCESS)
        return FM_PSK_TLS_FAILED;
    mbedtls_ssl_config_init(tls);
    mbedtls_ssl_init(&session.tls);
    status = mbedtls_ssl_config_defaults(tls, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT);
    if (!status) {
        mbedtls_ssl_conf_rng(tls, random_bytes, 0);
        mbedtls_ssl_conf_ciphersuites(tls, suites);
        mbedtls_ssl_conf_groups(tls, groups);
        mbedtls_ssl_conf_tls13_key_exchange_modes(tls, MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_PSK_EPHEMERAL);
        status = mbedtls_ssl_conf_psk(tls, config->key, FM_PSK_TLS_KEY_BYTES,
                                      (const unsigned char *)config->identity, identity);
    }
    if (!status)
        status = mbedtls_ssl_setup(&session.tls, tls);
    session.last_error = status;
    return status ? FM_PSK_TLS_FAILED : 0;
}

int FM_PskTls_open(const FM_PskTlsIo *io)
{
    int status = mbedtls_ssl_session_reset(&session.tls);
    session.last_error = status;
    if (status)
        return FM_PSK_TLS_FAILED;
    session.io = *io;
    mbedtls_ssl_set_bio(&session.tls, 0, io_send, io_receive, 0);
    return 0;
}

int FM_PskTls_handshake(void)
{
    return outcome(mbedtls_ssl_handshake(&session.tls));
}

int FM_PskTls_read(void *data, uint32_t bytes)
{
    const int moved = mbedtls_ssl_read(&session.tls, data, bytes);
    return moved ? outcome(moved) : FM_PSK_TLS_CLOSED;
}

int FM_PskTls_write(const void *data, uint32_t bytes)
{
    return outcome(mbedtls_ssl_write(&session.tls, data, bytes));
}

uint32_t FM_PskTls_pending(void)
{
    return (uint32_t)mbedtls_ssl_get_bytes_avail(&session.tls);
}

void FM_PskTls_close(void)
{
    (void)mbedtls_ssl_close_notify(&session.tls);
}

int FM_PskTls_lastError(void)
{
    return session.last_error;
}

_Static_assert(sizeof(mbedtls_sha256_context) <= sizeof(FM_PskTlsSha256), "SHA-256 state fits");

static mbedtls_sha256_context *sha256(FM_PskTlsSha256 *hash)
{
    return (mbedtls_sha256_context *)(void *)hash->state;
}

/* The software implementation cannot fail. */
void FM_PskTlsSha256_start(FM_PskTlsSha256 *hash)
{
    mbedtls_sha256_init(sha256(hash));
    (void)mbedtls_sha256_starts(sha256(hash), 0);
}

void FM_PskTlsSha256_add(FM_PskTlsSha256 *hash, const void *data, uint32_t bytes)
{
    (void)mbedtls_sha256_update(sha256(hash), data, bytes);
}

void FM_PskTlsSha256_finish(FM_PskTlsSha256 *hash, uint8_t digest[32])
{
    (void)mbedtls_sha256_finish(sha256(hash), digest);
    mbedtls_sha256_free(sha256(hash));
}
