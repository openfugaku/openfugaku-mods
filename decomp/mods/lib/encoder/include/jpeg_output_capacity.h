#ifndef JPEG_OUTPUT_CAPACITY_H
#define JPEG_OUTPUT_CAPACITY_H

/* Capacity after the live allocation's prefix and stock final alignment.
 * Callers supply addresses in one physical DRAM window and a checked extent;
 * record layout, identity and alias translation belong to the body adapter. */
static inline unsigned int jpeg_output_extent_capacity(unsigned int destination,
    unsigned int base, unsigned int bytes, unsigned int maximum, unsigned int end)
{
    unsigned int offset, available;
    if (!base || base >= end || bytes > maximum || bytes > end - base || destination < base)
        return 0;
    offset = destination - base;
    if (offset >= bytes) return 0;
    available = bytes - offset;
    return available > 64u ? (available - 64u) & ~7u : 0;
}

static inline unsigned int jpeg_output_retry_target(unsigned int capacity)
{
    return capacity * 9u / 10u;
}

static inline unsigned int jpeg_output_retry_threshold(unsigned int target)
{
    return target * 95u / 100u;
}
#endif
