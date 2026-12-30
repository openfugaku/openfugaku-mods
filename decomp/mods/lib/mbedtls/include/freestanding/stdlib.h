#ifndef FM_FREESTANDING_STDLIB_H
#define FM_FREESTANDING_STDLIB_H

#include <stddef.h>

#ifndef NULL
#define NULL ((void *) 0)
#endif

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *pointer, size_t size);
void free(void *pointer);
void abort(void) __attribute__((noreturn));
int abs(int value);
long labs(long value);

#endif
