#ifndef FM_MESSAGE_AUTH_H
#define FM_MESSAGE_AUTH_H

#include <stddef.h>

/* Authenticate up to five message fragments with a 32-byte key. Return nonzero on success. */
int FM_MessageAuth_sha256(const unsigned char key[32], size_t count,
                          const unsigned char *parts[], const size_t sizes[],
                          unsigned char digest[32]);

#endif
