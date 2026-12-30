#ifndef FM_LIFETIME_HEAP_H
#define FM_LIFETIME_HEAP_H

/* Stock heap blocks the region owns. TEARDOWN frees those still allocated,
 * after every other held resource has stopped. XPP must explicitly select
 * memory/xpp/native-heap; without it allocation returns null. Native heap
 * initialization is a caller precondition; no heap is created by this API. */
void *x70_malloc(unsigned int bytes);
/* Same ownership as x70_malloc, but always from the stock heap, never from a
 * provider's own arena. Free with x70_free. */
void *x70_malloc_stock(unsigned int bytes);
void *x70_calloc(unsigned int count, unsigned int size);
void x70_free(void *block);

#endif
