#ifndef FM_TLS_PLATFORM_H
#define FM_TLS_PLATFORM_H

#include <stddef.h>

/* Platform hooks for the Mbed TLS build. The camera binds these before it
 * initializes TLS; the host test provides them in tests/host_platform.c. */
void *fm_tls_calloc(size_t count, size_t size);
void fm_tls_free(void *pointer);

/* Seconds since the Unix epoch. Writes the value through timer when it is
 * non-NULL, matching the C time() interface used by Mbed TLS. */
long long fm_tls_time(long long *timer);

/* Fills output with length bytes of cryptographic entropy. Returns 0 on
 * success and sets *estimate_bits to the amount of entropy collected. */
int fm_tls_entropy(unsigned char *output, size_t length, size_t *estimate_bits);

#endif /* FM_TLS_PLATFORM_H */
