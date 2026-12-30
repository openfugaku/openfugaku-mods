#ifndef FM_HIDDEN_SET_H
#define FM_HIDDEN_SET_H

/* A hidden flag per stable key: the keys are ascending and the caller owns the
 * bit storage (one bit per key index, rounded up to 32-bit words). */

/* Index of key in keys[0, count), or -1. */
int FM_hidden_index(const unsigned int *keys, unsigned int count, unsigned int key);

/* Use a known index when walking the set in key order. */
static inline int FM_hidden_bit(const unsigned int *bits, unsigned int index)
{
    return !!(bits[index / 32] & (1u << (index % 32)));
}

/* 1 when key is hidden; 0 when shown or outside the set. */
int FM_hidden_has(const unsigned int *keys, unsigned int count, const unsigned int *bits,
                  unsigned int key);

/* Apply a resolved index. Return 1 if changed, 0 if already set, or
 * -22 for a missing key or an attempt to hide the last visible item.
 * Callers without a last-item guard pass 0 for last. */
int FM_hidden_update(unsigned int *bits, int index, int hidden, int last);

#endif
