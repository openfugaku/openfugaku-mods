#ifndef FM_BASE64URL_H
#define FM_BASE64URL_H

#include <stddef.h>

/* The caller supplies room for the encoded text and its terminating NUL. */
void FM_Base64Url_encode(char *out, const void *data, size_t size);

/* Returns decoded bytes, or -1 for invalid input or insufficient space. */
int FM_Base64Url_decode(void *out, size_t capacity, const void *text, size_t size);

#endif
