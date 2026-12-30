#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "fm_tls_platform.h"

void *fm_tls_calloc(size_t count, size_t size)
{
    return calloc(count, size);
}

void fm_tls_free(void *pointer)
{
    free(pointer);
}

long long fm_tls_time(long long *timer)
{
    long long now = (long long) time(NULL);
    if (timer != NULL) {
        *timer = now;
    }
    return now;
}

int fm_tls_entropy(unsigned char *output, size_t length, size_t *estimate_bits)
{
    FILE *source = fopen("/dev/urandom", "rb");
    size_t read_length;

    if (source == NULL) {
        return -1;
    }
    read_length = fread(output, 1, length, source);
    fclose(source);
    if (read_length != length) {
        return -1;
    }
    *estimate_bits = length * 8;
    return 0;
}
