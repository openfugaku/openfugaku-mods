#ifndef FM_TLS_CONFIG_H
#define FM_TLS_CONFIG_H

#include "fm_tls_platform.h"

/* Platform hooks. Allocation and time are the only C library facilities
 * Mbed TLS may reach; the camera binds both through fm_tls_platform.h. */
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_CALLOC_MACRO fm_tls_calloc
#define MBEDTLS_PLATFORM_FREE_MACRO fm_tls_free
#define MBEDTLS_HAVE_TIME
#define MBEDTLS_PLATFORM_TIME_MACRO fm_tls_time
#define MBEDTLS_PLATFORM_TIME_TYPE_MACRO long long
#define MBEDTLS_HAVE_TIME_DATE
#define MBEDTLS_PLATFORM_GMTIME_R_ALT
#define MBEDTLS_PLATFORM_MS_TIME_ALT

/* Entropy and random number generation. mbedtls_hardware_poll() is the
 * adapter over fm_tls_entropy() in fm_tls_platform.c. */
#define MBEDTLS_ENTROPY_C
#define MBEDTLS_ENTROPY_HARDWARE_ALT
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_CTR_DRBG_C

/* Transport and TLS 1.3 client. */
#define MBEDTLS_NET_C
#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_CLI_C
#define MBEDTLS_SSL_PROTO_TLS1_3
#define MBEDTLS_SSL_TLS1_3_COMPATIBILITY_MODE
#define MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_EPHEMERAL_ENABLED
#define MBEDTLS_SSL_KEEP_PEER_CERTIFICATE
#define MBEDTLS_SSL_SERVER_NAME_INDICATION
#define MBEDTLS_SSL_CIPHERSUITES MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256

/* X.509 parsing with PEM input. The trusted-certificate callback lets the
 * OTA client resolve roots from its PEM buffer on demand. */
#define MBEDTLS_X509_USE_C
#define MBEDTLS_X509_CRT_PARSE_C
#define MBEDTLS_X509_RSASSA_PSS_SUPPORT
#define MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK

/* Parsing a certificate resolves its signature algorithm OID. Root
 * self-signatures are never verified, but the three SHA-1-signed RSA roots in
 * the Mozilla bundle still have to parse as trust anchors. This marks SHA-1
 * as a digest the md module knows and adds its signature OIDs without
 * compiling MBEDTLS_SHA1_C. The md dispatcher has no SHA-1 implementation, so
 * verifying a SHA-1 signature still fails. */
#define MBEDTLS_MD_CAN_SHA1

#define MBEDTLS_PK_C
#define MBEDTLS_PK_PARSE_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C
#define MBEDTLS_OID_C
#define MBEDTLS_BASE64_C
#define MBEDTLS_PEM_PARSE_C

/* PSA crypto implements the TLS 1.3 key schedule and AEAD operations. The
 * PSA feature set follows from the legacy modules enabled here. */
#define MBEDTLS_PSA_CRYPTO_C

/* Symmetric algorithms used by TLS and, later, SSH. */
#define MBEDTLS_AES_C
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_AES_FEWER_TABLES
#define MBEDTLS_CIPHER_C
#define MBEDTLS_CIPHER_MODE_CTR
#define MBEDTLS_MD_C
#define MBEDTLS_HKDF_C
#define MBEDTLS_CHACHA20_C
#define MBEDTLS_POLY1305_C
#define MBEDTLS_CHACHAPOLY_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_SHA384_C
#define MBEDTLS_SHA512_C

/* Asymmetric algorithms shared by TLS, certificate verification and SSH. */
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_RSA_C
#define MBEDTLS_PKCS1_V15
#define MBEDTLS_PKCS1_V21
#define MBEDTLS_ECP_C
#define MBEDTLS_ECDH_C
#define MBEDTLS_ECDSA_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_DP_SECP384R1_ENABLED
#define MBEDTLS_ECP_DP_CURVE25519_ENABLED

/* Explicit buffer sizes; TLS 1.3 does not support variable-length buffers.
 * The input buffer must accept the protocol maximum record size; a smaller
 * value rejects a server record that arrives in one piece. */
#define MBEDTLS_SSL_IN_CONTENT_LEN 16384
#define MBEDTLS_SSL_OUT_CONTENT_LEN 4096

/* Size options. */
#define MBEDTLS_MPI_MAX_SIZE 512
#define MBEDTLS_ECP_MAX_BITS 384
#define MBEDTLS_ECP_WINDOW_SIZE 2
#define MBEDTLS_ECP_FIXED_POINT_OPTIM 0
#define MBEDTLS_ECP_NIST_OPTIM
#define MBEDTLS_PSA_KEY_SLOT_COUNT 8

#endif /* FM_TLS_CONFIG_H */
