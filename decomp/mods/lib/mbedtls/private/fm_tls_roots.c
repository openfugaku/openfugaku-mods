#include <string.h>

#include "fm_mbedtls_root_bundle.h"
#include "mbedtls/pem.h"
#include "mbedtls/platform.h"

#define BEGIN_MARKER "-----BEGIN CERTIFICATE-----"
#define END_MARKER "-----END CERTIFICATE-----"
#define BEGIN_LENGTH (sizeof(BEGIN_MARKER) - 1U)
#define END_LENGTH (sizeof(END_MARKER) - 1U)

/* A larger block cannot be a root this configuration parses; the cap also
 * bounds the scratch copy taken out of a malformed bundle. */
#define BLOCK_LIMIT 16384U

static size_t find_bytes(const unsigned char *haystack, size_t haystack_size,
                         const char *needle, size_t needle_size,
                         size_t start)
{
    size_t position;
    if (needle_size == 0U || haystack_size < needle_size) {
        return haystack_size;
    }
    for (position = start; position + needle_size <= haystack_size;
         ++position) {
        if (haystack[position] == (unsigned char) needle[0] &&
            memcmp(haystack + position, needle, needle_size) == 0) {
            return position;
        }
    }
    return haystack_size;
}

static int locate_block(const unsigned char *pem, size_t pem_size, size_t from,
                        size_t *begin, size_t *end)
{
    size_t footer;
    *begin = find_bytes(pem, pem_size, BEGIN_MARKER, BEGIN_LENGTH, from);
    if (*begin == pem_size) {
        return 0;
    }
    footer = find_bytes(pem, pem_size, END_MARKER, END_LENGTH,
                        *begin + BEGIN_LENGTH);
    if (footer == pem_size) {
        return 0;
    }
    *end = footer + END_LENGTH;
    return 1;
}

static int copy_block(FmTlsRootBundle *bundle, size_t begin, size_t end)
{
    size_t length = end - begin;
    if (length + 1U > bundle->block_capacity) {
        return -1;
    }
    memcpy(bundle->block, bundle->pem + begin, length);
    bundle->block[length] = 0;
    return 0;
}

static int parse_block(FmTlsRootBundle *bundle, size_t begin, size_t end)
{
    mbedtls_x509_crt certificate;
    int result;

    if (copy_block(bundle, begin, end) != 0) {
        return -1;
    }
    mbedtls_x509_crt_init(&certificate);
    result = mbedtls_x509_crt_parse(&certificate, bundle->block,
                                    end - begin + 1U);
    mbedtls_x509_crt_free(&certificate);
    return result == 0 ? 0 : -1;
}

void fm_tls_root_bundle_init(FmTlsRootBundle *bundle)
{
    if (bundle != NULL) {
        memset(bundle, 0, sizeof(*bundle));
    }
}

int fm_tls_root_bundle_open(FmTlsRootBundle *bundle, const unsigned char *pem,
                            size_t pem_size)
{
    size_t begin = 0U, end = 0U, cursor = 0U, largest = 0U, length;

    if (bundle == NULL || pem == NULL || pem_size == 0U) {
        return MBEDTLS_ERR_X509_BAD_INPUT_DATA;
    }
    fm_tls_root_bundle_init(bundle);
    bundle->pem = pem;
    bundle->pem_size = pem_size;

    while (locate_block(pem, pem_size, cursor, &begin, &end)) {
        length = end - begin;
        if (length > largest) {
            largest = length;
        }
        cursor = end;
    }
    if (largest == 0U) {
        return FM_TLS_ROOTS_NO_ANCHORS;
    }
    if (largest > BLOCK_LIMIT) {
        largest = BLOCK_LIMIT;
    }
    bundle->block = (unsigned char *) mbedtls_calloc(largest + 1U, 1U);
    if (bundle->block == NULL) {
        return MBEDTLS_ERR_X509_ALLOC_FAILED;
    }
    bundle->block_capacity = largest + 1U;

    cursor = 0U;
    while (locate_block(pem, pem_size, cursor, &begin, &end)) {
        ++bundle->certificates;
        if (parse_block(bundle, begin, end) == 0) {
            ++bundle->anchors;
        } else {
            ++bundle->skipped;
        }
        cursor = end;
    }
    if (bundle->anchors == 0U) {
        mbedtls_free(bundle->block);
        bundle->block = NULL;
        bundle->block_capacity = 0U;
        return FM_TLS_ROOTS_NO_ANCHORS;
    }
    return 0;
}

void fm_tls_root_bundle_close(FmTlsRootBundle *bundle)
{
    if (bundle == NULL) {
        return;
    }
    mbedtls_free(bundle->block);
    fm_tls_root_bundle_init(bundle);
}

static int contains(const unsigned char *haystack, size_t haystack_size,
                    const unsigned char *needle, size_t needle_size)
{
    size_t position;
    if (needle_size == 0U || haystack_size < needle_size) {
        return 0;
    }
    for (position = 0U; position + needle_size <= haystack_size; ++position) {
        if (memcmp(haystack + position, needle, needle_size) == 0) {
            return 1;
        }
    }
    return 0;
}

static int parse_candidate(const unsigned char *der, size_t der_size,
                           const mbedtls_x509_buf *issuer,
                           mbedtls_x509_crt **candidates)
{
    mbedtls_x509_crt *candidate;
    mbedtls_x509_crt *last;

    candidate = (mbedtls_x509_crt *) mbedtls_calloc(1U, sizeof(*candidate));
    if (candidate == NULL) {
        return MBEDTLS_ERR_X509_ALLOC_FAILED;
    }
    mbedtls_x509_crt_init(candidate);
    if (mbedtls_x509_crt_parse_der(candidate, der, der_size) != 0 ||
        candidate->subject_raw.len != issuer->len ||
        memcmp(candidate->subject_raw.p, issuer->p, issuer->len) != 0) {
        mbedtls_x509_crt_free(candidate);
        mbedtls_free(candidate);
        return 0;
    }
    if (*candidates == NULL) {
        *candidates = candidate;
        return 0;
    }
    for (last = *candidates; last->next != NULL; last = last->next) {
    }
    last->next = candidate;
    return 0;
}

int fm_tls_root_bundle_callback(void *context, const mbedtls_x509_crt *child,
                                mbedtls_x509_crt **candidates)
{
    FmTlsRootBundle *bundle = (FmTlsRootBundle *) context;
    const unsigned char *der;
    size_t begin = 0U, end = 0U, cursor = 0U, der_size = 0U, used;
    mbedtls_pem_context pem;
    int result = 0;

    if (bundle == NULL || child == NULL || candidates == NULL) {
        return MBEDTLS_ERR_X509_BAD_INPUT_DATA;
    }
    *candidates = NULL;
    if (bundle->block == NULL || child->issuer_raw.len == 0U) {
        return 0;
    }

    while (locate_block(bundle->pem, bundle->pem_size, cursor, &begin, &end)) {
        cursor = end;
        if (copy_block(bundle, begin, end) != 0) {
            continue;
        }
        mbedtls_pem_init(&pem);
        if (mbedtls_pem_read_buffer(&pem, BEGIN_MARKER, END_MARKER,
                                    bundle->block, NULL, 0U, &used) != 0) {
            mbedtls_pem_free(&pem);
            continue;
        }
        der = mbedtls_pem_get_buffer(&pem, &der_size);
        if (der != NULL &&
            contains(der, der_size, child->issuer_raw.p,
                     child->issuer_raw.len)) {
            result = parse_candidate(der, der_size, &child->issuer_raw,
                                     candidates);
            if (result != 0) {
                mbedtls_x509_crt_free(*candidates);
                mbedtls_free(*candidates);
                *candidates = NULL;
                mbedtls_pem_free(&pem);
                return result;
            }
        }
        mbedtls_pem_free(&pem);
    }
    return 0;
}
