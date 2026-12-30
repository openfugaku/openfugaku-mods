#ifndef FM_MEMORY_MAP_H
#define FM_MEMORY_MAP_H

/* How the processor maps a range of addresses now. Every answer is a
 * snapshot: stock owns the tables and may change them later. */

#include <stdint.h>

/* The first run of a range: bytes that are all unmapped, or all mapped to
 * consecutive physical addresses with one set of attributes. */
struct FM_MemoryMapRun {
    uint64_t physical;          /* where the run's first byte goes; 0 when unmapped */
    unsigned int bytes;         /* how much of the range the run covers, at least 1 */
    uint8_t mapped;             /* a translation exists */
    uint8_t normal;             /* Normal memory, not Device or Strongly-ordered */
    uint8_t inner_cached;       /* the mapping's inner cache policy is not Non-cacheable */
    uint8_t outer_cached;
    uint8_t readable;           /* a privileged read is permitted */
    uint8_t writable;           /* a privileged write is permitted */
};

/* Fills *out with the run that begins at start: the longest part of
 * [start, start + bytes) that is physically contiguous with one set of
 * attributes, or unmapped throughout. The caller asks again from where the
 * run ends. 1 when *out is filled; 0 when the range is empty or wraps, or
 * the tables cannot be read, which the caller treats as a refusal. */
int FM_MemoryMap_describe(const void *start, unsigned int bytes, struct FM_MemoryMapRun *out);

/* 1 when the mapping can be read on this body now, 0 when every describe
 * returns 0. */
int FM_MemoryMap_available(void);

#endif
