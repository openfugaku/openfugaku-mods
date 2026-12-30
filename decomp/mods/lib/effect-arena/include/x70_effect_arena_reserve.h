#ifndef X70_EFFECT_ARENA_RESERVE_H
#define X70_EFFECT_ARENA_RESERVE_H
/* The arena's storage contract. Adapters implement these with a body's own
 * spare memory, the graphics pool or the stock heap; none of that depends on
 * the passes' slice layout, which stays with the body's layout library. */

#define X70_EFFECT_ARENA_LINE 32u

/* `bytes` of storage, 32-byte aligned, or 0; and the return of that storage.
 * Task context. */
unsigned char *x70_effect_arena_reserve(unsigned int bytes);
void x70_effect_arena_unreserve(unsigned char *arena);

#endif
