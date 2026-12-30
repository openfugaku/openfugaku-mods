#ifndef FM_MBEDTLS_ROOT_BUNDLE_H
#define FM_MBEDTLS_ROOT_BUNDLE_H

#include <stddef.h>

#include "mbedtls/x509_crt.h"

/* PEM trust-anchor bundle resolved on demand during chain verification.
 *
 * Opening the bundle counts the roots this build can parse and keeps only the
 * caller's PEM bytes plus one scratch block. The certificate callback then
 * parses the root whose subject matches the certificate being verified instead
 * of every root in the bundle. The caller keeps the PEM buffer alive and
 * registers fm_tls_root_bundle_callback() with mbedtls_ssl_conf_ca_cb().
 */

/* No certificate in the bundle parsed with this build's algorithm set. */
#define FM_TLS_ROOTS_NO_ANCHORS (-1)

typedef struct FmTlsRootBundle {
    const unsigned char *pem;   /* Caller-owned; valid until close. */
    size_t pem_size;
    unsigned char *block;
    size_t block_capacity;
    unsigned int certificates;  /* PEM certificate blocks found. */
    unsigned int anchors;       /* Blocks this build parsed as certificates. */
    unsigned int skipped;       /* Blocks it could not parse. */
} FmTlsRootBundle;

/* Zero the bundle. Safe on an unopened bundle. */
void fm_tls_root_bundle_init(FmTlsRootBundle *bundle);

/* Count the bundle's roots without retaining them. Returns 0 when at least one
 * root parsed, FM_TLS_ROOTS_NO_ANCHORS when none did, and a negative Mbed TLS
 * error code otherwise. The PEM buffer must remain valid until close. */
int fm_tls_root_bundle_open(FmTlsRootBundle *bundle, const unsigned char *pem,
                            size_t pem_size);

void fm_tls_root_bundle_close(FmTlsRootBundle *bundle);

/* mbedtls_x509_crt_ca_cb_t for mbedtls_ssl_conf_ca_cb(). Returns the roots
 * whose subject encoding equals the child's issuer, or no candidates. */
int fm_tls_root_bundle_callback(void *context, const mbedtls_x509_crt *child,
                                mbedtls_x509_crt **candidates);

#endif /* FM_MBEDTLS_ROOT_BUNDLE_H */
