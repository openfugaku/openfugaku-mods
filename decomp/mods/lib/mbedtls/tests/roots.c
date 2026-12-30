#include <stdio.h>
#include <stdlib.h>

#include "fm_mbedtls_root_bundle.h"
#include "mbedtls/platform.h"

static unsigned char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    unsigned char *bytes;
    long size;

    if (file == NULL || fseek(file, 0, SEEK_END) != 0) {
        if (file != NULL) {
            fclose(file);
        }
        return NULL;
    }
    size = ftell(file);
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    bytes = (unsigned char *) malloc((size_t) size + 1U);
    if (bytes == NULL ||
        fread(bytes, 1U, (size_t) size, file) != (size_t) size) {
        free(bytes);
        fclose(file);
        return NULL;
    }
    fclose(file);
    bytes[size] = 0;
    *length = (size_t) size;
    return bytes;
}

static unsigned int candidate_count(mbedtls_x509_crt *candidates)
{
    unsigned int count = 0U;
    mbedtls_x509_crt *cursor;
    for (cursor = candidates; cursor != NULL; cursor = cursor->next) {
        ++count;
    }
    return count;
}

int main(int argc, char **argv)
{
    FmTlsRootBundle bundle;
    mbedtls_x509_crt chain;
    mbedtls_x509_crt *candidates = NULL;
    unsigned char *bundle_pem;
    unsigned char *child_pem;
    size_t bundle_size = 0U;
    size_t child_size = 0U;
    int status;

    if (argc != 3) {
        fprintf(stderr, "usage: %s BUNDLE_PEM CHILD_PEM\n", argv[0]);
        return 2;
    }
    bundle_pem = read_file(argv[1], &bundle_size);
    if (bundle_pem == NULL) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 2;
    }
    status = fm_tls_root_bundle_open(&bundle, bundle_pem, bundle_size);
    printf("open=%d certificates=%u anchors=%u skipped=%u\n", status,
           bundle.certificates, bundle.anchors, bundle.skipped);
    if (status != 0) {
        free(bundle_pem);
        return 1;
    }

    mbedtls_x509_crt_init(&chain);
    child_pem = read_file(argv[2], &child_size);
    if (child_pem == NULL) {
        fprintf(stderr, "cannot read %s\n", argv[2]);
        fm_tls_root_bundle_close(&bundle);
        free(bundle_pem);
        return 2;
    }
    if (mbedtls_x509_crt_parse(&chain, child_pem, child_size + 1U) != 0) {
        fprintf(stderr, "cannot parse %s\n", argv[2]);
        free(child_pem);
        fm_tls_root_bundle_close(&bundle);
        free(bundle_pem);
        return 1;
    }

    status = fm_tls_root_bundle_callback(&bundle, &chain, &candidates);
    printf("callback=%d candidates=%u\n", status,
           candidate_count(candidates));
    mbedtls_x509_crt_free(candidates);
    mbedtls_free(candidates);
    mbedtls_x509_crt_free(&chain);
    fm_tls_root_bundle_close(&bundle);
    free(child_pem);
    free(bundle_pem);
    return 0;
}
