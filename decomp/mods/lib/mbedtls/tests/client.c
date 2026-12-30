#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mbedtls/net_sockets.h"
#include "mbedtls/psa_util.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#include "fm_mbedtls_root_bundle.h"

#if defined(MBEDTLS_DEBUG_C)
#include "mbedtls/debug.h"

static void tls_debug(void *context, int level, const char *file, int line,
                      const char *message)
{
    (void) context;
    (void) level;
    fprintf(stderr, "%s:%d: %s", file, line, message);
}
#endif

static int read_ca(const char *path, unsigned char *buffer, size_t size)
{
    FILE *file = fopen(path, "rb");
    size_t length;

    if (file == NULL) {
        return -1;
    }
    length = fread(buffer, 1, size - 1, file);
    fclose(file);
    if (length == 0 || length == size - 1) {
        return -1;
    }
    buffer[length] = '\0';
    return (int) length;
}

int main(int argc, char **argv)
{
    static unsigned char ca_buffer[16384];
    FmTlsRootBundle roots;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_entropy_context entropy;
    mbedtls_net_context net;
    const char *version, *suite;
    const char request[] = "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n";
    unsigned char response[512];
    int ret, ca_length, received;

    if (argc != 4) {
        fprintf(stderr, "usage: %s HOST PORT CA_PEM\n", argv[0]);
        return 2;
    }

    ca_length = read_ca(argv[3], ca_buffer, sizeof(ca_buffer));
    if (ca_length < 0) {
        fprintf(stderr, "failed to read CA file\n");
        return 1;
    }

    fm_tls_root_bundle_init(&roots);
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_ctr_drbg_init(&drbg);
    mbedtls_entropy_init(&entropy);
    mbedtls_net_init(&net);

    ret = psa_crypto_init();
    if (ret != PSA_SUCCESS) {
        fprintf(stderr, "psa_crypto_init=%d\n", ret);
        goto exit;
    }
    ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                NULL, 0);
    if (ret != 0) {
        fprintf(stderr, "mbedtls_ctr_drbg_seed=%d\n", ret);
        goto exit;
    }
    ret = fm_tls_root_bundle_open(&roots, ca_buffer, (size_t) ca_length);
    if (ret != 0) {
        fprintf(stderr, "fm_tls_root_bundle_open=%d\n", ret);
        goto exit;
    }
    ret = mbedtls_net_connect(&net, argv[1], argv[2], MBEDTLS_NET_PROTO_TCP);
    if (ret != 0) {
        fprintf(stderr, "mbedtls_net_connect=%d\n", ret);
        goto exit;
    }
    ret = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                      MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) {
        fprintf(stderr, "mbedtls_ssl_config_defaults=%d\n", ret);
        goto exit;
    }
    mbedtls_ssl_conf_min_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_max_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_ca_cb(&conf, fm_tls_root_bundle_callback, &roots);
    mbedtls_ssl_conf_tls13_key_exchange_modes(
        &conf, MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_EPHEMERAL);
#if defined(MBEDTLS_DEBUG_C)
    mbedtls_debug_set_threshold(4);
    mbedtls_ssl_conf_dbg(&conf, tls_debug, NULL);
#endif

    ret = mbedtls_ssl_setup(&ssl, &conf);
    if (ret != 0) {
        fprintf(stderr, "mbedtls_ssl_setup=%d\n", ret);
        goto exit;
    }
    ret = mbedtls_ssl_set_hostname(&ssl, "localhost");
    if (ret != 0) {
        fprintf(stderr, "mbedtls_ssl_set_hostname=%d\n", ret);
        goto exit;
    }
    mbedtls_ssl_set_bio(&ssl, &net, mbedtls_net_send, mbedtls_net_recv, NULL);

    do {
        ret = mbedtls_ssl_handshake(&ssl);
    } while (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE);
    if (ret != 0) {
        fprintf(stderr, "mbedtls_ssl_handshake=%d\n", ret);
        goto exit;
    }
    if (mbedtls_ssl_get_verify_result(&ssl) != 0) {
        fprintf(stderr, "verify=%u\n",
                (unsigned int) mbedtls_ssl_get_verify_result(&ssl));
        goto exit;
    }

    version = mbedtls_ssl_get_version(&ssl);
    suite = mbedtls_ssl_get_ciphersuite(&ssl);
    printf("version=%s\nciphersuite=%s\n", version, suite);

    ret = mbedtls_ssl_write(&ssl, (const unsigned char *) request,
                            sizeof(request) - 1);
    if (ret != (int) sizeof(request) - 1) {
        fprintf(stderr, "mbedtls_ssl_write=%d\n", ret);
        goto exit;
    }
    do {
        received = mbedtls_ssl_read(&ssl, response, sizeof(response) - 1);
    } while (received == MBEDTLS_ERR_SSL_WANT_READ ||
             received == MBEDTLS_ERR_SSL_WANT_WRITE ||
             received == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET);
    if (received <= 0) {
        fprintf(stderr, "mbedtls_ssl_read=%d\n", received);
        goto exit;
    }
    response[received] = '\0';
    printf("response=%s\n", strstr((char *) response, "HTTP/1.0 200") != NULL ?
           "ok" : "unexpected");
    ret = 0;

exit:
    mbedtls_ssl_close_notify(&ssl);
    mbedtls_net_free(&net);
    fm_tls_root_bundle_close(&roots);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
    mbedtls_psa_crypto_free();
    return ret == 0 ? 0 : 1;
}
