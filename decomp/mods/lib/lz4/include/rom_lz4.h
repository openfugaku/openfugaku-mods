/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef ROM_LZ4_H
#define ROM_LZ4_H
#include <stddef.h>
#include <stdint.h>

static inline void *rom_lz4_copy(void *destination, const void *source, size_t size)
{
    volatile uint8_t *d = destination;
    const uint8_t *s = source;
    for (size_t i = 0; i < size; ++i) d[i] = s[i];
    return destination;
}
static inline void *rom_lz4_move(void *destination, const void *source, size_t size)
{
    volatile uint8_t *d = destination;
    const uint8_t *s = source;
    if ((uintptr_t)d <= (uintptr_t)s) return rom_lz4_copy(destination, source, size);
    while (size) { --size; d[size] = s[size]; }
    return destination;
}
static inline void *rom_lz4_set(void *destination, int value, size_t size)
{
    volatile uint8_t *d = destination;
    for (size_t i = 0; i < size; ++i) d[i] = (uint8_t)value;
    return destination;
}
#define LZ4_FREESTANDING 1
#define LZ4_MEMORY_USAGE 10
#define LZ4_FORCE_MEMORY_ACCESS 0
#define LZ4_DISABLE_DEPRECATE_WARNINGS
#define LZ4_memcpy rom_lz4_copy
#define LZ4_memmove rom_lz4_move
#define LZ4_memset rom_lz4_set
#include "lz4.h"
#endif
