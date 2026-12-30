/* Mbed TLS platform hooks over the stock X70 TCP/IP heap and wpa_supplicant
 * entropy source. */
#include <limits.h>
#include <stddef.h>
#include <string.h>
#include <time.h>

#include "fm_tls_platform.h"

extern void *netx_allocate_heap_bytes(unsigned int bytes);
extern void netx_free_heap_bytes(void *payload);
extern int random_get_bytes(void *buffer, size_t length);

void *fm_tls_calloc(size_t count, size_t size)
{
    size_t total;
    void *memory;

    if (count != 0 && size > (size_t)UINT_MAX / count) {
        return NULL;
    }
    total = count * size;
    if (total == 0) {
        return NULL;
    }
    memory = netx_allocate_heap_bytes((unsigned int)total);
    if (memory != NULL) {
        memset(memory, 0, total);
    }
    return memory;
}

void fm_tls_free(void *pointer)
{
    if (pointer != NULL) {
        netx_free_heap_bytes(pointer);
    }
}

long long fm_tls_time(long long *timer)
{
    struct timespec now;
    long long seconds = 0;

    if (clock_gettime(CLOCK_REALTIME, &now) == 0) {
        seconds = (long long)now.tv_sec;
    }
    if (timer != NULL) {
        *timer = seconds;
    }
    return seconds;
}

int fm_tls_entropy(unsigned char *output, size_t length, size_t *estimate_bits)
{
    if (estimate_bits != NULL) {
        *estimate_bits = 0;
    }
    if (output == NULL && length != 0) {
        return -1;
    }
    if (random_get_bytes(output, length) != 0) {
        return -1;
    }
    if (estimate_bits != NULL) {
        *estimate_bits = length * 8;
    }
    return 0;
}
