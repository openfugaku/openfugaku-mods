#ifndef FM_QUIRC_STDLIB_H
#define FM_QUIRC_STDLIB_H
#include <stddef.h>

void *FM_Quirc_malloc(size_t size);
void FM_Quirc_free(void *pointer);
void *FM_Quirc_calloc(size_t count, size_t size);

#define malloc FM_Quirc_malloc
#define calloc FM_Quirc_calloc
#define free FM_Quirc_free
static inline int abs(int value) { return value < 0 ? -value : value; }

#endif
