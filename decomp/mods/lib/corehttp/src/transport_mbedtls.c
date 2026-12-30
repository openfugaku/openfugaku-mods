/*
 * Mbed TLS transport for FreeRTOS coreHTTP.
 *
 * Adapted from FreeRTOS transport_mbedtls.c
 * (https://github.com/FreeRTOS/FreeRTOS/blob/48d4714c71da903b39baa4615b623525a0c0e2a3/FreeRTOS-Plus/Source/Application-Protocols/network_transport/transport_mbedtls.c),
 * Copyright (C) 2020 Amazon.com, Inc. or its affiliates, MIT license.
 * The FreeRTOS task and logging dependencies are removed, TLS 1.3 setup uses
 * Mbed TLS 3.6 with a CTR-DRBG seeded from the hardware entropy hook, and the
 * TCP connection uses the X70 BSD socket layer.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "fm_corehttp_platform.h"
#include "fm_corehttp_transport.h"

#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#define MAX_RESOLVED_ADDRESSES 4U

static void copy_string(char *destination, size_t capacity, const char *source)
{
    size_t length = strlen(source);
    if (length >= capacity) {
        length = capacity - 1U;
    }
    memcpy(destination, source, length);
    destination[length] = '\0';
}

static int set_socket_timeout(int descriptor, int option, uint32_t timeout_ms)
{
    struct timeval timeout;
    timeout.tv_sec = (long) (timeout_ms / 1000U);
    timeout.tv_usec = (long) ((timeout_ms % 1000U) * 1000U);
    return setsockopt(descriptor, SOL_SOCKET, option, &timeout,
                      (socklen_t) sizeof(timeout));
}

static FmHttpsStatus open_tcp_socket(const char *host, const char *port,
                                     uint32_t receive_timeout_ms,
                                     uint32_t send_timeout_ms,
                                     int *connected_descriptor)
{
    struct in_addr addresses[MAX_RESOLVED_ADDRESSES];
    struct sockaddr_in address;
    size_t count = 0U, index;
    uint32_t parsed_port = 0U;
    const char *digit;
    int descriptor;

    if (fm_corehttp_resolve_ipv4(host, addresses, MAX_RESOLVED_ADDRESSES,
                                 &count) != 0) {
        return FM_HTTPS_RESOLVE_FAILED;
    }
    if (count == 0U) {
        return FM_HTTPS_RESOLVE_FAILED;
    }

    for (digit = port; *digit != '\0'; ++digit) {
        if (*digit < '0' || *digit > '9') {
            return FM_HTTPS_INVALID_ARGUMENT;
        }
        parsed_port = parsed_port * 10U + (uint32_t) (*digit - '0');
        if (parsed_port > 65535U) {
            return FM_HTTPS_INVALID_ARGUMENT;
        }
    }
    if (parsed_port == 0U) {
        return FM_HTTPS_INVALID_ARGUMENT;
    }

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons((uint16_t) parsed_port);
    for (index = 0U; index < count; ++index) {
        descriptor = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (descriptor < 0) {
            continue;
        }
        address.sin_addr = addresses[index];
        if (set_socket_timeout(descriptor, SO_RCVTIMEO,
                               receive_timeout_ms) != 0 ||
            set_socket_timeout(descriptor, SO_SNDTIMEO, send_timeout_ms) != 0 ||
            connect(descriptor, (const struct sockaddr *) &address,
                    (socklen_t) sizeof(address)) != 0) {
            close(descriptor);
            continue;
        }
        *connected_descriptor = descriptor;
        return FM_HTTPS_OK;
    }
    return FM_HTTPS_CONNECT_FAILED;
}

static int32_t transport_recv(NetworkContext_t *context, void *buffer,
                              size_t length)
{
    FmCoreHttpTransport *transport = (FmCoreHttpTransport *) context;
    int result;
    if (transport == NULL || buffer == NULL ||
        length == 0U || length > (size_t) INT32_MAX) {
        return -1;
    }
    result = mbedtls_ssl_read(&transport->ssl, buffer, length);
    if (result == MBEDTLS_ERR_SSL_TIMEOUT ||
        result == MBEDTLS_ERR_SSL_WANT_READ ||
        result == MBEDTLS_ERR_SSL_WANT_WRITE ||
        result == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
        return 0;
    }
    return result;
}

static int32_t transport_send(NetworkContext_t *context, const void *buffer,
                              size_t length)
{
    FmCoreHttpTransport *transport = (FmCoreHttpTransport *) context;
    int result;
    if (transport == NULL || buffer == NULL ||
        length == 0U || length > (size_t) INT32_MAX) {
        return -1;
    }
    result = mbedtls_ssl_write(&transport->ssl, buffer, length);
    if (result == MBEDTLS_ERR_SSL_TIMEOUT ||
        result == MBEDTLS_ERR_SSL_WANT_READ ||
        result == MBEDTLS_ERR_SSL_WANT_WRITE ||
        result == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
        return 0;
    }
    return result;
}

TransportInterface_t fm_corehttp_transport_interface(
    FmCoreHttpTransport *transport)
{
    TransportInterface_t result;
    result.recv = transport_recv;
    result.send = transport_send;
    result.writev = NULL;
    result.pNetworkContext = (NetworkContext_t *) transport;
    return result;
}

FmHttpsStatus fm_corehttp_transport_connect(
    FmCoreHttpTransport *transport, const char *host, const char *port,
    FmTlsRootBundle *roots, uint32_t receive_timeout_ms,
    uint32_t send_timeout_ms)
{
    int descriptor;
    int result;
    psa_status_t psa_status;
    FmHttpsStatus status;

    if (transport == NULL || host == NULL || port == NULL || roots == NULL) {
        return FM_HTTPS_INVALID_ARGUMENT;
    }

    fm_corehttp_transport_disconnect(transport);
    mbedtls_net_init(&transport->net);
    mbedtls_ssl_init(&transport->ssl);
    mbedtls_ssl_config_init(&transport->tls_config);
    mbedtls_entropy_init(&transport->entropy);
    mbedtls_ctr_drbg_init(&transport->ctr_drbg);
    transport->connected = 0U;

    status = open_tcp_socket(host, port, receive_timeout_ms,
                             send_timeout_ms, &descriptor);
    if (status != FM_HTTPS_OK) {
        return status;
    }
    transport->net.fd = descriptor;

    psa_status = psa_crypto_init();
    if (psa_status != PSA_SUCCESS) {
        fm_corehttp_transport_disconnect(transport);
        return FM_HTTPS_TLS_SETUP_FAILED;
    }
    result = mbedtls_ssl_config_defaults(
        &transport->tls_config, MBEDTLS_SSL_IS_CLIENT,
        MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (result != 0) {
        fm_corehttp_transport_disconnect(transport);
        return FM_HTTPS_TLS_SETUP_FAILED;
    }
    result = mbedtls_ctr_drbg_seed(&transport->ctr_drbg,
                                   mbedtls_entropy_func,
                                   &transport->entropy, NULL, 0U);
    if (result != 0) {
        fm_corehttp_transport_disconnect(transport);
        return FM_HTTPS_TLS_SETUP_FAILED;
    }
    mbedtls_ssl_conf_rng(&transport->tls_config, mbedtls_ctr_drbg_random,
                         &transport->ctr_drbg);
    mbedtls_ssl_conf_min_tls_version(&transport->tls_config,
                                     MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_max_tls_version(&transport->tls_config,
                                     MBEDTLS_SSL_VERSION_TLS1_3);
    mbedtls_ssl_conf_authmode(&transport->tls_config,
                              MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_cb(&transport->tls_config,
                           fm_tls_root_bundle_callback, roots);
    mbedtls_ssl_conf_tls13_key_exchange_modes(
        &transport->tls_config,
        MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_EPHEMERAL);

    result = mbedtls_ssl_setup(&transport->ssl, &transport->tls_config);
    if (result == 0) {
        result = mbedtls_ssl_set_hostname(&transport->ssl, host);
    }
    if (result != 0) {
        fm_corehttp_transport_disconnect(transport);
        return FM_HTTPS_TLS_SETUP_FAILED;
    }
    mbedtls_ssl_set_bio(&transport->ssl, &transport->net, mbedtls_net_send,
                        mbedtls_net_recv, NULL);

    do {
        result = mbedtls_ssl_handshake(&transport->ssl);
    } while (result == MBEDTLS_ERR_SSL_WANT_READ ||
             result == MBEDTLS_ERR_SSL_WANT_WRITE);
    {
        unsigned int verify = mbedtls_ssl_get_verify_result(&transport->ssl);
        if (result != 0 || verify != 0U) {
            fm_https_last_handshake_error = result;
            fm_https_last_verify_result = verify;
            fm_corehttp_transport_disconnect(transport);
            return FM_HTTPS_TLS_HANDSHAKE_FAILED;
        }
    }

    copy_string(transport->host, sizeof(transport->host), host);
    copy_string(transport->port, sizeof(transport->port), port);
    transport->connected = 1U;
    return FM_HTTPS_OK;
}

void fm_corehttp_transport_disconnect(FmCoreHttpTransport *transport)
{
    if (transport == NULL) {
        return;
    }
    if (transport->connected != 0U) {
        (void) mbedtls_ssl_close_notify(&transport->ssl);
    }
    mbedtls_ssl_free(&transport->ssl);
    mbedtls_ssl_config_free(&transport->tls_config);
    mbedtls_net_close(&transport->net);
    mbedtls_ctr_drbg_free(&transport->ctr_drbg);
    mbedtls_entropy_free(&transport->entropy);
    transport->connected = 0U;
}
