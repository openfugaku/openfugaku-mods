#ifndef FM_PSK_TLS_CONFIG_H
#define FM_PSK_TLS_CONFIG_H
/* Mbed TLS for one job: a TLS 1.3 server that accepts only an external
 * pre-shared key with an ephemeral X25519 exchange. No certificates, no
 * session tickets, no early data, no other cipher suite. */

/* Memory comes from the caller's pool through the library's own allocator;
 * until FM_PskTls_start sets it up there is none (psk_tls.c). */
#include <stddef.h>
void *FM_PskTls_noAllocation(size_t count, size_t bytes);
void FM_PskTls_noRelease(void *memory);
void FM_PskTls_exit(int status);
/* Only object identifiers would be printed, and nothing here prints one. */
int FM_PskTls_noText(char *text, size_t bytes, const char *format, ...);
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_STD_CALLOC FM_PskTls_noAllocation
#define MBEDTLS_PLATFORM_STD_FREE FM_PskTls_noRelease
#define MBEDTLS_MEMORY_BUFFER_ALLOC_C
#define MBEDTLS_PLATFORM_EXIT_MACRO FM_PskTls_exit
#define MBEDTLS_PLATFORM_SNPRINTF_MACRO FM_PskTls_noText

/* Random numbers: SHA-256 HMAC_DRBG over the caller's entropy callback
 * (mbedtls_hardware_poll in psk_tls.c). */
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_C
#define MBEDTLS_ENTROPY_HARDWARE_ALT
#define MBEDTLS_ENTROPY_FORCE_SHA256
#define MBEDTLS_ENTROPY_MIN_HARDWARE 32
#define MBEDTLS_HMAC_DRBG_C
#define MBEDTLS_PSA_HMAC_DRBG_MD_TYPE MBEDTLS_MD_SHA256

#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_SRV_C
#define MBEDTLS_SSL_PROTO_TLS1_3
#define MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_PSK_EPHEMERAL_ENABLED
#define MBEDTLS_SSL_CIPHERSUITES MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256
/* The TLS 1.3 code needs this declared even without certificates. */
#define MBEDTLS_SSL_KEEP_PEER_CERTIFICATE
/* A client may send a full record; ours stay small (one request reply part). */
#define MBEDTLS_SSL_IN_CONTENT_LEN 16384
#define MBEDTLS_SSL_OUT_CONTENT_LEN 4096

#define MBEDTLS_PSA_CRYPTO_C
#define MBEDTLS_PSA_KEY_SLOT_COUNT 8
#define MBEDTLS_CIPHER_C
#define MBEDTLS_MD_C
#define MBEDTLS_HKDF_C
#define MBEDTLS_CHACHA20_C
#define MBEDTLS_POLY1305_C
#define MBEDTLS_CHACHAPOLY_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C
#define MBEDTLS_OID_C

#define MBEDTLS_BIGNUM_C
#define MBEDTLS_NO_UDBL_DIVISION /* no 128-bit division routine here */
#define MBEDTLS_ECP_C
#define MBEDTLS_ECDH_C
#define MBEDTLS_ECP_DP_CURVE25519_ENABLED
#define MBEDTLS_MPI_MAX_SIZE 64
#define MBEDTLS_ECP_WINDOW_SIZE 2
#define MBEDTLS_ECP_FIXED_POINT_OPTIM 0

#endif
