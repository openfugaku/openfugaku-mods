/* Minimal <stdlib.h> for the freestanding ARM32 build. */
#ifndef NUTTX_NET_ARM_STDLIB_H
#define NUTTX_NET_ARM_STDLIB_H

#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *memory, size_t size);
void free(void *memory);
char *strdup(const char *string);
void qsort(void *base, size_t count, size_t size,
           int (*compare)(const void *, const void *));
int atoi(const char *string);
char *getenv(const char *name);

#endif /* NUTTX_NET_ARM_STDLIB_H */
