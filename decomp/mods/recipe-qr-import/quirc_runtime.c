/* Caller-side allocation for the pinned quirc detector. */
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "x70_lifetime.h"

void *FM_Quirc_malloc(size_t bytes)
{
    return bytes <= UINT_MAX ? x70_malloc((unsigned int)bytes) : NULL;
}

void FM_Quirc_free(void *pointer)
{
    x70_free(pointer);
}

void *FM_Quirc_calloc(size_t count, size_t size)
{
    if (size && count > SIZE_MAX / size)
        return NULL;

    size_t bytes = count * size;
    void *memory = FM_Quirc_malloc(bytes);
    if (memory)
        memset(memory, 0, bytes);
    return memory;
}
