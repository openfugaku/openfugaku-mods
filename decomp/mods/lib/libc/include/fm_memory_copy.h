/* Stock APIs can declare a 32-bit memset count on a 64-bit target.
 * Copy-only callers can use this declaration without importing memset. */
#ifndef FM_MEMORY_COPY_H
#define FM_MEMORY_COPY_H
#include <stddef.h>

void *memcpy(void *dest, const void *src, size_t n);

#endif
