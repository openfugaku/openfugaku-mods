#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core_http_client.h"
#include "fm_corehttp.h"
#include "fm_corehttp_transport.h"
#include "fm_tls_platform.h"

#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

int fm_https_last_handshake_error;
unsigned int fm_https_last_verify_result;

struct FmHttpsClient {
    FmHttpsConfig config;
    FmTlsRootBundle roots;
    FmCoreHttpTransport transport;
    unsigned int connections_opened;
};

typedef struct ParsedHttpsUrl {
    char host[FM_COREHTTP_HOST_CAPACITY];
    char port[FM_COREHTTP_PORT_CAPACITY];
    const char *path;
    size_t path_length;
} ParsedHttpsUrl;

static int ascii_lower(int character)
{
    if (character >= 'A' && character <= 'Z') {
        return character + ('a' - 'A');
    }
    return character;
}

static int scheme_is_https(const char *url)
{
    static const char scheme[] = "https://";
    size_t index;
    for (index = 0U; index < sizeof(scheme) - 1U; ++index) {
        if (url[index] == '\0' ||
            ascii_lower((unsigned char) url[index]) != scheme[index]) {
            return 0;
        }
    }
    return 1;
}

static int valid_port(const char *start, size_t length)
{
    size_t index;
    unsigned long value = 0UL;
    if (length == 0U) {
        return 0;
    }
    for (index = 0U; index < length; ++index) {
        unsigned long digit;
        if (start[index] < '0' || start[index] > '9') {
            return 0;
        }
        digit = (unsigned long) (start[index] - '0');
        value = value * 10UL + digit;
        if (value > 65535UL) {
            return 0;
        }
    }
    return value != 0UL;
}

static FmHttpsStatus parse_url(const char *url, ParsedHttpsUrl *parsed)
{
    const char *authority, *authority_end, *colon = NULL, *cursor;
    size_t authority_length, host_length, port_length = 3U;
    size_t index;

    if (url == NULL || parsed == NULL || !scheme_is_https(url)) {
        return FM_HTTPS_INVALID_URL;
    }
    authority = url + 8U;
    authority_end = authority;
    while (*authority_end != '\0' && *authority_end != '/' &&
           *authority_end != '?' && *authority_end != '#') {
        ++authority_end;
    }
    authority_length = (size_t) (authority_end - authority);
    if (authority_length == 0U) {
        return FM_HTTPS_INVALID_URL;
    }
    for (cursor = authority; cursor < authority_end; ++cursor) {
        if (*cursor == '@' || *cursor == '[' || *cursor == ']' ||
            (unsigned char) *cursor <= 0x20U) {
            return FM_HTTPS_INVALID_URL;
        }
        if (*cursor == ':') {
            if (colon != NULL) {
                return FM_HTTPS_INVALID_URL;
            }
            colon = cursor;
        }
    }

    if (colon != NULL) {
        host_length = (size_t) (colon - authority);
        port_length = (size_t) (authority_end - colon - 1);
        if (!valid_port(colon + 1, port_length)) {
            return FM_HTTPS_INVALID_URL;
        }
        if (port_length >= sizeof(parsed->port)) {
            return FM_HTTPS_INVALID_URL;
        }
        memcpy(parsed->port, colon + 1, port_length);
        parsed->port[port_length] = '\0';
    } else {
        host_length = authority_length;
        memcpy(parsed->port, "443", 4U);
    }
    if (host_length == 0U || host_length >= sizeof(parsed->host)) {
        return FM_HTTPS_INVALID_URL;
    }
    memcpy(parsed->host, authority, host_length);
    parsed->host[host_length] = '\0';

    if (*authority_end == '#' ||
        (*authority_end == '?' && *(authority_end + 1) == '\0')) {
        return FM_HTTPS_INVALID_URL;
    }
    for (cursor = authority_end; *cursor != '\0'; ++cursor) {
        if (*cursor == '#' || (unsigned char) *cursor <= 0x20U) {
            return FM_HTTPS_INVALID_URL;
        }
    }
    if (*authority_end == '\0') {
        parsed->path = "/";
        parsed->path_length = 1U;
    } else {
        parsed->path = authority_end;
        parsed->path_length = strlen(authority_end);
    }
    for (index = 0U; index < parsed->path_length; ++index) {
        if (parsed->path[index] == '#') {
            return FM_HTTPS_INVALID_URL;
        }
    }
    return FM_HTTPS_OK;
}

FmHttpsClient *fm_https_client_create(const FmHttpsConfig *config,
                                     FmHttpsStatus *status)
{
    FmHttpsClient *client;
    int result;

    if (status != NULL) {
        *status = FM_HTTPS_INVALID_ARGUMENT;
    }
    if (config == NULL || config->root_ca_pem == NULL ||
        config->root_ca_pem_size == 0U || config->request_buffer == NULL ||
        config->request_buffer_size == 0U || config->response_buffer == NULL ||
        config->response_buffer_size == 0U) {
        return NULL;
    }

    client = (FmHttpsClient *) fm_tls_calloc(1U, sizeof(*client));
    if (client == NULL) {
        if (status != NULL) {
            *status = FM_HTTPS_OUT_OF_MEMORY;
        }
        return NULL;
    }
    client->config = *config;
    fm_tls_root_bundle_init(&client->roots);
    mbedtls_net_init(&client->transport.net);
    mbedtls_ssl_init(&client->transport.ssl);
    mbedtls_ssl_config_init(&client->transport.tls_config);
    mbedtls_entropy_init(&client->transport.entropy);
    mbedtls_ctr_drbg_init(&client->transport.ctr_drbg);
    if (psa_crypto_init() != PSA_SUCCESS) {
        if (status != NULL) {
            *status = FM_HTTPS_TLS_SETUP_FAILED;
        }
        fm_https_client_destroy(client);
        return NULL;
    }
    result = fm_tls_root_bundle_open(&client->roots, config->root_ca_pem,
                                     config->root_ca_pem_size);
    if (result != 0) {
        if (status != NULL) {
            *status = result == FM_TLS_ROOTS_NO_ANCHORS
                          ? FM_HTTPS_NO_TRUST_ANCHORS
                          : (result == MBEDTLS_ERR_X509_ALLOC_FAILED
                                 ? FM_HTTPS_OUT_OF_MEMORY
                                 : FM_HTTPS_TLS_SETUP_FAILED);
        }
        fm_https_client_destroy(client);
        return NULL;
    }
    if (status != NULL) {
        *status = FM_HTTPS_OK;
    }
    return client;
}

void fm_https_client_disconnect(FmHttpsClient *client)
{
    if (client != NULL) {
        fm_corehttp_transport_disconnect(&client->transport);
    }
}

void fm_https_client_destroy(FmHttpsClient *client)
{
    if (client == NULL) {
        return;
    }
    fm_corehttp_transport_disconnect(&client->transport);
    fm_tls_root_bundle_close(&client->roots);
    fm_tls_free(client);
}

static int same_connection(const FmHttpsClient *client,
                           const ParsedHttpsUrl *url)
{
    return client->transport.connected != 0U &&
           strcmp(client->transport.host, url->host) == 0 &&
           strcmp(client->transport.port, url->port) == 0;
}

static FmHttpsStatus ensure_connection(FmHttpsClient *client,
                                       const ParsedHttpsUrl *url)
{
    FmHttpsStatus status;
    if (same_connection(client, url)) {
        return FM_HTTPS_OK;
    }
    fm_https_client_disconnect(client);
    status = fm_corehttp_transport_connect(
        &client->transport, url->host, url->port, &client->roots,
        client->config.receive_timeout_ms, client->config.send_timeout_ms);
    if (status == FM_HTTPS_OK) {
        ++client->connections_opened;
    }
    return status;
}

static int parse_decimal(const char **cursor, const char *end,
                         uint64_t *value)
{
    uint64_t result = 0U;
    int found = 0;
    while (*cursor < end && **cursor >= '0' && **cursor <= '9') {
        unsigned int digit = (unsigned int) (**cursor - '0');
        if (result > (UINT64_MAX - digit) / 10U) {
            return 0;
        }
        result = result * 10U + digit;
        ++*cursor;
        found = 1;
    }
    *value = result;
    return found;
}

static int parse_content_range(const HTTPResponse_t *response,
                               uint64_t *first, uint64_t *last,
                               uint64_t *total)
{
    const char *value;
    const char *cursor;
    const char *end;
    size_t length;
    size_t prefix = sizeof("bytes ") - 1U;
    if (HTTPClient_ReadHeader(response, "Content-Range",
                              sizeof("Content-Range") - 1U, &value,
                              &length) != HTTPSuccess) {
        return 0;
    }
    cursor = value;
    end = value + length;
    if ((size_t) (end - cursor) <= prefix ||
        memcmp(cursor, "bytes ", prefix) != 0) {
        return 0;
    }
    cursor += prefix;
    if (!parse_decimal(&cursor, end, first) || cursor == end ||
        *cursor++ != '-' || !parse_decimal(&cursor, end, last) ||
        cursor == end || *cursor++ != '/' || cursor == end ||
        !parse_decimal(&cursor, end, total)) {
        return 0;
    }
    while (cursor < end && *cursor == ' ') {
        ++cursor;
    }
    return cursor == end && *first <= *last && *last < *total;
}

static FmHttpsStatus send_request(FmHttpsClient *client,
                                  const ParsedHttpsUrl *url,
                                  const char *method, size_t method_length,
                                  const FmHttpsHeader *headers,
                                  size_t header_count,
                                  const uint8_t *body, size_t body_length,
                                  size_t start_offset, int ranged,
                                  int32_t range_end, FmHttpsSink sink,
                                  void *sink_context,
                                  FmHttpsResponse *response,
                                  FmHttpsCapturedHeader *capture,
                                  uint64_t *served_start,
                                  uint64_t *served_end,
                                  uint64_t *resource_size)
{
    HTTPRequestHeaders_t request;
    HTTPRequestInfo_t request_info;
    HTTPResponse_t parsed_response;
    TransportInterface_t transport;
    HTTPStatus_t http_status;
    uint64_t ignored_start, ignored_end, ignored_size;

    memset(&request, 0, sizeof(request));
    memset(&request_info, 0, sizeof(request_info));
    memset(&parsed_response, 0, sizeof(parsed_response));
    request.pBuffer = client->config.request_buffer;
    request.bufferLen = client->config.request_buffer_size;
    request_info.pMethod = method;
    request_info.methodLen = method_length;
    request_info.pPath = url->path;
    request_info.pathLen = url->path_length;
    request_info.pHost = url->host;
    request_info.hostLen = strlen(url->host);
    request_info.reqFlags = HTTP_REQUEST_KEEP_ALIVE_FLAG;

    http_status = HTTPClient_InitializeRequestHeaders(&request, &request_info);
    {
        size_t index;
        for (index = 0U; http_status == HTTPSuccess && index < header_count;
             ++index) {
            http_status = HTTPClient_AddHeader(
                &request, headers[index].name, strlen(headers[index].name),
                headers[index].value, strlen(headers[index].value));
        }
    }
    if (http_status == HTTPSuccess && ranged) {
        http_status = HTTPClient_AddRangeHeader(&request, (int32_t) start_offset,
                                                range_end);
    }
    if (http_status != HTTPSuccess) {
        return http_status == HTTPInsufficientMemory
                   ? FM_HTTPS_INVALID_ARGUMENT
                   : FM_HTTPS_HTTP_FAILED;
    }

    parsed_response.pBuffer = client->config.response_buffer;
    parsed_response.bufferLen = client->config.response_buffer_size;
    transport = fm_corehttp_transport_interface(&client->transport);
    http_status = HTTPClient_Send(&transport, &request, body, body_length,
                                  &parsed_response, 0U);
    if (http_status == HTTPPartialResponse ||
        http_status == HTTPInsufficientMemory) {
        return FM_HTTPS_RESPONSE_TOO_LARGE;
    }
    if (http_status != HTTPSuccess) {
        return FM_HTTPS_HTTP_FAILED;
    }
    if (ranged && parsed_response.statusCode != 206U) {
        return FM_HTTPS_RANGE_UNSUPPORTED;
    }
    if (ranged && !parse_content_range(
                      &parsed_response,
                      served_start != NULL ? served_start : &ignored_start,
                      served_end != NULL ? served_end : &ignored_end,
                      resource_size != NULL ? resource_size : &ignored_size)) {
        return FM_HTTPS_RANGE_UNSUPPORTED;
    }
    if (ranged && resource_size != NULL &&
        *resource_size > (uint64_t) SIZE_MAX) {
        return FM_HTTPS_RESPONSE_TOO_LARGE;
    }

    if (response != NULL) {
        response->status_code = parsed_response.statusCode;
        response->body_length = parsed_response.bodyLen;
        response->content_length = parsed_response.contentLength;
        response->flags = parsed_response.respFlags;
        response->connections_opened = client->connections_opened;
    }
    if (capture != NULL && capture->name != NULL && capture->value != NULL &&
        capture->capacity != 0u) {
        const char *value = NULL;
        size_t length = 0u;
        capture->value[0] = 0;
        if (HTTPClient_ReadHeader(&parsed_response, capture->name,
                                  strlen(capture->name), &value,
                                  &length) == HTTPSuccess &&
            value != NULL) {
            if (length >= capture->capacity) {
                length = capture->capacity - 1u;
            }
            memcpy(capture->value, value, length);
            capture->value[length] = 0;
        }
    }
    if (parsed_response.bodyLen != 0U && sink != NULL &&
        sink(sink_context, parsed_response.pBody, parsed_response.bodyLen) != 0) {
        return FM_HTTPS_SINK_FAILED;
    }
    if ((parsed_response.respFlags & HTTP_RESPONSE_CONNECTION_CLOSE_FLAG) != 0U) {
        fm_https_client_disconnect(client);
    }
    return FM_HTTPS_OK;
}

static FmHttpsStatus request_with_retry(FmHttpsClient *client,
                                        const ParsedHttpsUrl *url,
                                        const char *method,
                                        size_t method_length,
                                        const FmHttpsHeader *headers,
                                        size_t header_count,
                                        const uint8_t *body,
                                        size_t body_length,
                                        size_t start_offset, int ranged,
                                        int32_t range_end, FmHttpsSink sink,
                                        void *sink_context,
                                        FmHttpsResponse *response,
                                        FmHttpsCapturedHeader *capture,
                                        uint64_t *served_start,
                                        uint64_t *served_end,
                                        uint64_t *resource_size)
{
    int reused = client->transport.connected != 0U;
    FmHttpsStatus status = send_request(
        client, url, method, method_length, headers, header_count, body,
        body_length, start_offset, ranged, range_end, sink, sink_context,
        response, capture, served_start, served_end, resource_size);
    if (status == FM_HTTPS_HTTP_FAILED && reused) {
        fm_https_client_disconnect(client);
        status = ensure_connection(client, url);
        if (status == FM_HTTPS_OK) {
            status = send_request(
                client, url, method, method_length, headers, header_count,
                body, body_length, start_offset, ranged, range_end, sink,
                sink_context, response, capture, served_start, served_end,
                resource_size);
        }
    }
    return status;
}

static FmHttpsStatus get_ranges(FmHttpsClient *client,
                                const ParsedHttpsUrl *url,
                                uint32_t start_offset, FmHttpsSink sink,
                                void *sink_context,
                                FmHttpsResponse *response)
{
    FmHttpsResponse local_response;
    FmHttpsResponse *result = response != NULL ? response : &local_response;
    uint32_t offset = start_offset;
    uint64_t resource_size = 0U;
    size_t delivered = 0U;
    size_t chunk = client->config.response_buffer_size / 2U;
    if (chunk > (size_t) INT32_MAX) {
        chunk = (size_t) INT32_MAX;
    }
    if (chunk == 0U) {
        return FM_HTTPS_INVALID_ARGUMENT;
    }
    memset(result, 0, sizeof(*result));
    for (;;) {
        uint64_t end = (uint64_t) offset + (uint64_t) chunk - 1U;
        uint64_t served_start, served_end;
        FmHttpsStatus status;
        if (end > (uint64_t) INT32_MAX) {
            end = (uint64_t) INT32_MAX;
        }
        status = ensure_connection(client, url);
        if (status != FM_HTTPS_OK) {
            return status;
        }
        status = request_with_retry(
            client, url, HTTP_METHOD_GET, sizeof(HTTP_METHOD_GET) - 1U, NULL,
            0U, NULL, 0U, offset, 1, (int32_t) end, sink, sink_context,
            result, NULL, &served_start, &served_end, &resource_size);
        if (status != FM_HTTPS_OK) {
            result->body_length = delivered;
            result->content_length = (size_t) resource_size;
            return status;
        }
        if (served_start != offset || served_end < served_start ||
            served_end > end || served_end >= resource_size) {
            return FM_HTTPS_RANGE_UNSUPPORTED;
        }
        if (result->body_length !=
            (size_t) (served_end - served_start + 1U)) {
            return FM_HTTPS_HTTP_FAILED;
        }
        if (result->body_length > SIZE_MAX - delivered) {
            return FM_HTTPS_RESPONSE_TOO_LARGE;
        }
        delivered += result->body_length;
        if (served_end + 1U >= resource_size) {
            break;
        }
        if (served_end >= (uint64_t) INT32_MAX) {
            return FM_HTTPS_INVALID_ARGUMENT;
        }
        offset = (uint32_t) (served_end + 1U);
    }
    result->body_length = delivered;
    result->content_length = (size_t) resource_size;
    result->status_code = 206U;
    result->connections_opened = client->connections_opened;
    return FM_HTTPS_OK;
}

FmHttpsStatus fm_https_get(FmHttpsClient *client, const char *url,
                           size_t start_offset, FmHttpsSink sink,
                           void *sink_context, FmHttpsResponse *response)
{
    ParsedHttpsUrl parsed;
    FmHttpsStatus status;

    if (response != NULL) {
        memset(response, 0, sizeof(*response));
    }
    if (client == NULL || url == NULL || start_offset > (size_t) INT32_MAX) {
        return FM_HTTPS_INVALID_ARGUMENT;
    }
    status = parse_url(url, &parsed);
    if (status != FM_HTTPS_OK) {
        return status;
    }
    status = ensure_connection(client, &parsed);
    if (status != FM_HTTPS_OK) {
        return status;
    }
    if (start_offset == 0U) {
        status = request_with_retry(
            client, &parsed, HTTP_METHOD_GET, sizeof(HTTP_METHOD_GET) - 1U,
            NULL, 0U, NULL, 0U, 0U, 0, 0, sink, sink_context, response, NULL,
            NULL, NULL, NULL);
    } else {
        status = get_ranges(client, &parsed, (uint32_t) start_offset, sink,
                            sink_context, response);
    }
    if (status == FM_HTTPS_RESPONSE_TOO_LARGE && start_offset == 0U) {
        /* The normal GET filled the caller's response buffer. No body was
         * delivered, so restart at byte zero with bounded range requests. */
        fm_https_client_disconnect(client);
        status = ensure_connection(client, &parsed);
        if (status == FM_HTTPS_OK) {
            status = get_ranges(client, &parsed, 0U, sink, sink_context,
                                response);
        }
    }
    return status;
}

FmHttpsStatus fm_https_post(FmHttpsClient *client, const char *url,
                            const FmHttpsHeader *headers,
                            size_t header_count, const uint8_t *body,
                            size_t body_length, FmHttpsSink sink,
                            void *sink_context, FmHttpsResponse *response,
                            FmHttpsCapturedHeader *capture)
{
    ParsedHttpsUrl parsed;
    FmHttpsStatus status;

    if (response != NULL) {
        memset(response, 0, sizeof(*response));
    }
    if (client == NULL || url == NULL ||
        (body == NULL && body_length != 0U) ||
        body_length > (size_t) INT32_MAX) {
        return FM_HTTPS_INVALID_ARGUMENT;
    }
    status = parse_url(url, &parsed);
    if (status != FM_HTTPS_OK) {
        return status;
    }
    status = ensure_connection(client, &parsed);
    if (status != FM_HTTPS_OK) {
        return status;
    }
    return request_with_retry(client, &parsed, HTTP_METHOD_POST,
                              sizeof(HTTP_METHOD_POST) - 1U, headers,
                              header_count, body, body_length, 0U, 0, 0, sink,
                              sink_context, response, capture, NULL, NULL,
                              NULL);
}

const char *fm_https_status_string(FmHttpsStatus status)
{
    switch (status) {
    case FM_HTTPS_OK: return "ok";
    case FM_HTTPS_INVALID_ARGUMENT: return "invalid argument";
    case FM_HTTPS_OUT_OF_MEMORY: return "out of memory";
    case FM_HTTPS_INVALID_URL: return "invalid URL";
    case FM_HTTPS_RESOLVE_FAILED: return "resolve failed";
    case FM_HTTPS_CONNECT_FAILED: return "connect failed";
    case FM_HTTPS_TLS_SETUP_FAILED: return "TLS setup failed";
    case FM_HTTPS_TLS_HANDSHAKE_FAILED: return "TLS handshake failed";
    case FM_HTTPS_HTTP_FAILED: return "HTTP failed";
    case FM_HTTPS_RESPONSE_TOO_LARGE: return "response too large";
    case FM_HTTPS_RANGE_UNSUPPORTED: return "range unsupported";
    case FM_HTTPS_SINK_FAILED: return "sink failed";
    case FM_HTTPS_NO_TRUST_ANCHORS: return "no usable trust anchors";
    }
    return "unknown status";
}
