/* Host check stub: the body without a cached pool, whose tables are the painter's own. */
#ifndef FM_GRAPHICS_POOL_H
#define FM_GRAPHICS_POOL_H
#define FM_GRAPHICS_POOL_UNCACHED 1
static inline void *FM_graphics_pool_data(unsigned int bytes) { (void)bytes; return 0; }
#endif
