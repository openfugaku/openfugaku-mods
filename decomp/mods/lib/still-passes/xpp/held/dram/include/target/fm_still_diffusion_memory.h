#ifndef FM_STILL_DIFFUSION_MEMORY_H
#define FM_STILL_DIFFUSION_MEMORY_H

/* The filter's planes and accumulators are the held arena's LOW and HIGH
 * slices, which other passes' memory overlaps, and its wide part. */
#define FM_STILL_HAS_DIFFUSION 1
#define FM_STILL_DIFFUSION_MEMORY .storage = 4u | 8u /* XPP_STILL_ARENA, XPP_STILL_ARENA_WIDE */

#endif
