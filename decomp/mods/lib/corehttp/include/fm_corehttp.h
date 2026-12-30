#ifndef FM_COREHTTP_H
#define FM_COREHTTP_H

#include <stddef.h>
#include <stdint.h>

/* HTTPS client and optional range offset. */

typedef enum FmHttpsStatus {
    FM_HTTPS_OK = 0,
    FM_HTTPS_INVALID_ARGUMENT = -1,
    FM_HTTPS_OUT_OF_MEMORY = -2,
    FM_HTTPS_INVALID_URL = -3,
    FM_HTTPS_RESOLVE_FAILED = -4,
    FM_HTTPS_CONNECT_FAILED = -5,
    FM_HTTPS_TLS_SETUP_FAILED = -6,
    FM_HTTPS_TLS_HANDSHAKE_FAILED = -7,
    FM_HTTPS_HTTP_FAILED = -8,
    FM_HTTPS_RESPONSE_TOO_LARGE = -9,
    FM_HTTPS_RANGE_UNSUPPORTED = -10,
    FM_HTTPS_SINK_FAILED = -11,
    FM_HTTPS_NO_TRUST_ANCHORS = -12
} FmHttpsStatus;

/* Return zero after accepting the bytes. A nonzero return stops the request
 * with FM_HTTPS_SINK_FAILED.
 */
typedef int (*FmHttpsSink)(void *context, const uint8_t *data, size_t length);

typedef struct FmHttpsConfig {
    const uint8_t *root_ca_pem;
    size_t root_ca_pem_size;
    uint8_t *request_buffer;
    size_t request_buffer_size;
    uint8_t *response_buffer;
    size_t response_buffer_size;
    uint32_t receive_timeout_ms;
    uint32_t send_timeout_ms;
} FmHttpsConfig;

typedef struct FmHttpsHeader {
    const char *name;
    const char *value;
} FmHttpsHeader;

/* An optional response header copied into the caller's buffer. */
typedef struct FmHttpsCapturedHeader {
    const char *name;
    char *value;
    size_t capacity;
} FmHttpsCapturedHeader;

typedef struct FmHttpsResponse {
    uint16_t status_code;
    size_t body_length;
    size_t content_length;
    uint32_t flags;
    unsigned int connections_opened;
} FmHttpsResponse;

typedef struct FmHttpsClient FmHttpsClient;

/* The last TLS handshake outcome: the Mbed TLS result and the certificate
 * verification result, kept for diagnostics after a failed connect. */
extern int fm_https_last_handshake_error;
extern unsigned int fm_https_last_verify_result;

/* Open the PEM trust-anchor bundle and allocate one keep-alive client. At
 * least one certificate in the bundle must parse. Roots are parsed as chain
 * verification needs them, so the PEM bytes must remain valid until
 * fm_https_client_destroy(). The request and response buffers are retained
 * for the same lifetime.
 */
FmHttpsClient *fm_https_client_create(const FmHttpsConfig *config,
                                     FmHttpsStatus *status);
void fm_https_client_destroy(FmHttpsClient *client);
void fm_https_client_disconnect(FmHttpsClient *client);

/* GET URL and pass its body to sink once coreHTTP has parsed the complete
 * response. A start_offset of zero sends a normal GET; a positive offset sends
 * Range: bytes=START- and requires a 206 response. The response buffer must
 * hold the complete encoded response for one request.
 */
FmHttpsStatus fm_https_get(FmHttpsClient *client, const char *url,
                           size_t start_offset, FmHttpsSink sink,
                           void *sink_context, FmHttpsResponse *response);

/* POST body to URL with the given headers. The response must fit the response
 * buffer; its body reaches sink once coreHTTP has parsed the response. */
FmHttpsStatus fm_https_post(FmHttpsClient *client, const char *url,
                            const FmHttpsHeader *headers,
                            size_t header_count, const uint8_t *body,
                            size_t body_length, FmHttpsSink sink,
                            void *sink_context, FmHttpsResponse *response,
                            FmHttpsCapturedHeader *capture);

const char *fm_https_status_string(FmHttpsStatus status);

#endif /* FM_COREHTTP_H */
