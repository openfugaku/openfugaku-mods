#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_corehttp.h"

#define FULL_SIZE 1024U
#define CHUNKED_SIZE 701U
#define LARGE_SIZE 40000U
#define RANGE_OFFSET 137U

static unsigned char request_buffer[1024];
static unsigned char response_buffer[16384];
static unsigned char *root_ca;

typedef struct Collected {
    unsigned char bytes[LARGE_SIZE + 1U];
    size_t length;
} Collected;

static int collect(void *context, const unsigned char *data, size_t length)
{
    Collected *collected = (Collected *) context;
    if (length > sizeof(collected->bytes) - collected->length) {
        return -1;
    }
    memcpy(collected->bytes + collected->length, data, length);
    collected->length += length;
    return 0;
}

static void fill_full(unsigned char *bytes)
{
    static const char digits[] = "0123456789abcdef";
    size_t index;
    for (index = 0U; index < FULL_SIZE; ++index) {
        bytes[index] = (unsigned char) digits[index % 16U];
    }
}

static void fill_chunked(unsigned char *bytes)
{
    size_t index;
    for (index = 0U; index < CHUNKED_SIZE; ++index) {
        bytes[index] = (unsigned char) ('A' + (index % 26U));
    }
}

static void fill_large(unsigned char *bytes)
{
    size_t index;
    for (index = 0U; index < LARGE_SIZE; ++index) {
        bytes[index] = (unsigned char) ('a' + (index % 26U));
    }
}

int fm_corehttp_resolve_ipv4(const char *hostname, struct in_addr *addresses,
                             size_t capacity, size_t *count)
{
    struct addrinfo hints, *found = NULL, *cursor;
    size_t written = 0U;
    int result;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    result = getaddrinfo(hostname, NULL, &hints, &found);
    if (result != 0) {
        return -1;
    }
    for (cursor = found; cursor != NULL && written < capacity;
         cursor = cursor->ai_next) {
        if (cursor->ai_family == AF_INET) {
            addresses[written++] =
                ((const struct sockaddr_in *) cursor->ai_addr)->sin_addr;
        }
    }
    freeaddrinfo(found);
    *count = written;
    return written == 0U ? -1 : 0;
}

static unsigned char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    unsigned char *bytes;
    long size;
    if (file == NULL || fseek(file, 0, SEEK_END) != 0) {
        if (file != NULL) fclose(file);
        return NULL;
    }
    size = ftell(file);
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    bytes = (unsigned char *) malloc((size_t) size);
    if (bytes == NULL || fread(bytes, 1U, (size_t) size, file) != (size_t) size) {
        free(bytes);
        fclose(file);
        return NULL;
    }
    fclose(file);
    *length = (size_t) size;
    return bytes;
}

static FmHttpsClient *make_client(const char *ca_path)
{
    FmHttpsConfig config;
    FmHttpsStatus status;
    unsigned char *ca;
    size_t ca_length;
    FmHttpsClient *client;
    ca = read_file(ca_path, &ca_length);
    if (ca == NULL) {
        fprintf(stderr, "cannot read %s\n", ca_path);
        return NULL;
    }
    memset(&config, 0, sizeof(config));
    config.root_ca_pem = ca;
    config.root_ca_pem_size = ca_length;
    config.request_buffer = request_buffer;
    config.request_buffer_size = sizeof(request_buffer);
    config.response_buffer = response_buffer;
    config.response_buffer_size = sizeof(response_buffer);
    config.receive_timeout_ms = 5000U;
    config.send_timeout_ms = 5000U;
    client = fm_https_client_create(&config, &status);
    if (client == NULL) {
        fprintf(stderr, "client: %s\n", fm_https_status_string(status));
        free(ca);
        return NULL;
    }
    root_ca = ca;
    return client;
}

static void release_client(FmHttpsClient *client)
{
    fm_https_client_destroy(client);
    free(root_ca);
    root_ca = NULL;
}

static int check_body(FmHttpsSink sink, const char *url, size_t offset,
                      const unsigned char *expected, size_t expected_length,
                      FmHttpsClient *client, FmHttpsResponse *response)
{
    Collected collected;
    FmHttpsStatus status;
    memset(&collected, 0, sizeof(collected));
    status = fm_https_get(client, url, offset, sink, &collected, response);
    if (status != FM_HTTPS_OK) {
        fprintf(stderr, "GET %s: %s\n", url,
                fm_https_status_string(status));
        return 1;
    }
    if (collected.length != expected_length ||
        memcmp(collected.bytes, expected, expected_length) != 0) {
        fprintf(stderr, "GET %s: body mismatch (%lu)\n", url,
                (unsigned long) collected.length);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    unsigned char full[FULL_SIZE], chunked[CHUNKED_SIZE], large[LARGE_SIZE];
    Collected collected;
    FmHttpsClient *client;
    FmHttpsResponse response;
    int failed = 0;

    if (argc < 6 || argc > 7) {
        fprintf(stderr,
                "usage: %s full HOST PORT CA URL\n"
                "       %s chunk HOST PORT CA URL\n"
                "       %s range HOST PORT CA URL\n"
                "       %s large HOST PORT CA URL\n"
                "       %s reuse HOST PORT CA FULL_URL CHUNK_URL\n"
                "       %s post HOST PORT CA URL\n"
                "       %s bad HOST PORT CA URL\n",
                argv[0], argv[0], argv[0], argv[0], argv[0], argv[0],
                argv[0]);
        return 2;
    }
    if ((!strcmp(argv[1], "reuse") && argc != 7) ||
        (strcmp(argv[1], "reuse") && argc != 6)) {
        fprintf(stderr, "reuse takes two URLs; other modes take one\n");
        return 2;
    }
    fill_full(full);
    fill_chunked(chunked);
    fill_large(large);
    client = make_client(argv[4]);
    if (client == NULL) {
        return 3;
    }
    if (!strcmp(argv[1], "bad")) {
        FmHttpsStatus status;
        memset(&collected, 0, sizeof(collected));
        status = fm_https_get(client, argv[5], 0U, collect, &collected,
                              &response);
        release_client(client);
        if (status == FM_HTTPS_OK) {
            fprintf(stderr, "untrusted certificate was accepted\n");
            return 1;
        }
        printf("refused=%s\n", fm_https_status_string(status));
        return 0;
    }
    if (!strcmp(argv[1], "full")) {
        failed = check_body(collect, argv[5], 0U, full, FULL_SIZE, client,
                            &response);
        if (!failed) {
            if (response.status_code != 200U ||
                response.content_length != FULL_SIZE)
                failed = 1;
        }
    } else if (!strcmp(argv[1], "chunk")) {
        failed = check_body(collect, argv[5], 0U, chunked, CHUNKED_SIZE,
                            client, &response);
        if (!failed) {
            if (response.status_code != 200U ||
                response.body_length != CHUNKED_SIZE)
                failed = 1;
        }
    } else if (!strcmp(argv[1], "range")) {
        failed = check_body(collect, argv[5], RANGE_OFFSET,
                            full + RANGE_OFFSET, FULL_SIZE - RANGE_OFFSET,
                            client, &response);
        if (!failed && response.status_code != 206U)
            failed = 1;
    } else if (!strcmp(argv[1], "large")) {
        failed = check_body(collect, argv[5], 0U, large, LARGE_SIZE, client,
                            &response);
        if (!failed) {
            if (response.status_code != 206U ||
                response.content_length != LARGE_SIZE)
                failed = 1;
        }
    } else if (!strcmp(argv[1], "reuse")) {
        failed = check_body(collect, argv[5], 0U, full, FULL_SIZE, client,
                            &response);
        if (!failed)
            failed = check_body(collect, argv[6], 0U, chunked, CHUNKED_SIZE,
                                client, &response);
    } else if (!strcmp(argv[1], "post")) {
        FmHttpsStatus status;
        static const FmHttpsHeader headers[] = {
            { "Content-Type", "application/octet-stream" },
        };
        memset(&collected, 0, sizeof(collected));
        status = fm_https_post(client, argv[5], headers,
                               sizeof(headers) / sizeof(headers[0]), full,
                               FULL_SIZE, collect, &collected, &response, NULL);
        if (status != FM_HTTPS_OK) {
            fprintf(stderr, "POST %s: %s\n", argv[5],
                    fm_https_status_string(status));
            failed = 1;
        } else if (response.status_code != 200U ||
                   collected.length != FULL_SIZE ||
                   memcmp(collected.bytes, full, FULL_SIZE) != 0) {
            fprintf(stderr, "POST %s: echo mismatch\n", argv[5]);
            failed = 1;
        }
    } else {
        fprintf(stderr, "unknown mode %s\n", argv[1]);
        release_client(client);
        return 2;
    }
    printf("mode=%s status=%u body=%lu connections=%u\n", argv[1],
           (unsigned int) response.status_code,
           (unsigned long) response.body_length,
           response.connections_opened);
    release_client(client);
    return failed;
}
