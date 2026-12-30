#ifndef FM_PSK_TLS_H
#define FM_PSK_TLS_H
/* One TLS 1.3 server session at a time, authenticated in both directions by a
 * 32-byte pre-shared key and forward secret through X25519. The caller owns
 * the connection: the library moves bytes through FM_PskTlsIo. One task. */
#include <stdint.h>

#define FM_PSK_TLS_KEY_BYTES 32u
#define FM_PSK_TLS_MEMORY_BYTES 0x18000u /* pool for FM_PskTls_start */

enum {
    FM_PSK_TLS_AGAIN = -1,  /* the connection has nothing to give or take now */
    FM_PSK_TLS_CLOSED = -2, /* the peer ended the session */
    FM_PSK_TLS_FAILED = -3, /* authentication, protocol, connection or memory */
};

typedef struct FM_PskTlsIo {
    /* Bytes moved (at least 1), FM_PSK_TLS_AGAIN, or FM_PSK_TLS_CLOSED. */
    int (*send)(void *context, const uint8_t *data, uint32_t bytes);
    int (*receive)(void *context, uint8_t *data, uint32_t bytes);
    void *context;
} FM_PskTlsIo;

typedef struct FM_PskTlsConfig {
    const uint8_t *key;   /* FM_PSK_TLS_KEY_BYTES, copied into the pool */
    const char *identity; /* the only client identity accepted; kept by reference */
    /* Fill `out` with unpredictable bytes; 0 on success. */
    int (*entropy)(void *context, uint8_t *out, uint32_t bytes);
    /* The pool's own checks found it damaged. Must not return. */
    void (*halt)(void *context);
    void *context;
} FM_PskTlsConfig;

/* Take the pool and seed the generator. 0 or FM_PSK_TLS_FAILED. Call once. */
int FM_PskTls_start(void *memory, uint32_t bytes, const FM_PskTlsConfig *config);
/* Prepare for one new connection, ending any earlier session. */
int FM_PskTls_open(const FM_PskTlsIo *io);
/* 0 when the client is authenticated; else AGAIN, CLOSED or FAILED. */
int FM_PskTls_handshake(void);
/* Bytes moved, or AGAIN, CLOSED or FAILED. */
int FM_PskTls_read(void *data, uint32_t bytes);
int FM_PskTls_write(const void *data, uint32_t bytes);
/* Bytes already decrypted that a read returns without the connection. */
uint32_t FM_PskTls_pending(void);
/* Tell the peer, if the connection still takes bytes, and end the session. */
void FM_PskTls_close(void);
/* Mbed TLS's code for the last failure, for a log. */
int FM_PskTls_lastError(void);

/* SHA-256 on its own. Needs no pool; any task, one state each. */
typedef struct FM_PskTlsSha256 {
    uint64_t state[16];
} FM_PskTlsSha256;
void FM_PskTlsSha256_start(FM_PskTlsSha256 *hash);
void FM_PskTlsSha256_add(FM_PskTlsSha256 *hash, const void *data, uint32_t bytes);
void FM_PskTlsSha256_finish(FM_PskTlsSha256 *hash, uint8_t digest[32]);
#endif
