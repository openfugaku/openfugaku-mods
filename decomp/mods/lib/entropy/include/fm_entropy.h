#ifndef FM_ENTROPY_H
#define FM_ENTROPY_H

#include <stddef.h>

/* Fill a buffer with random bytes. Return nonzero on success. */
int FM_Entropy_fill(void *buffer, size_t length);

#endif
