#ifndef FM_COREHTTP_TRANSPORT_H
#define FM_COREHTTP_TRANSPORT_H

#include <stdint.h>

#include "core_http_client.h"
#include "fm_corehttp.h"
#include "fm_mbedtls_root_bundle.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

#define FM_COREHTTP_HOST_CAPACITY 256
#define FM_COREHTTP_PORT_CAPACITY 6

typedef struct FmCoreHttpTransport {
    mbedtls_net_context net;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config tls_config;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    char host[FM_COREHTTP_HOST_CAPACITY];
    char port[FM_COREHTTP_PORT_CAPACITY];
    unsigned char connected;
} FmCoreHttpTransport;

FmHttpsStatus fm_corehttp_transport_connect(
    FmCoreHttpTransport *transport, const char *host, const char *port,
    FmTlsRootBundle *roots, uint32_t receive_timeout_ms,
    uint32_t send_timeout_ms);
void fm_corehttp_transport_disconnect(FmCoreHttpTransport *transport);
TransportInterface_t fm_corehttp_transport_interface(
    FmCoreHttpTransport *transport);

#endif /* FM_COREHTTP_TRANSPORT_H */
