#ifndef FM_MEMORY_RUNTIME_H
#define FM_MEMORY_RUNTIME_H

/* One caller-owned block, taken from the graphics pool and falling back to
 * the stock heap; the owner keeps it only while its data is needed and
 * releases it through the same record. A pool block is handed out through
 * its cached alias where the body's facts prove that alias write-back
 * memory (target-facts/), else uncached as the pool gives it. Between cores
 * the lib/caches rules hold: the writer cleans, the reader invalidates. */
struct FM_MemoryRuntime {
    unsigned int graphics;   /* graphics pool block, 0 when the heap supplied it */
    union {
        void *heap;          /* x70_malloc block (graphics 0) */
        unsigned int lines;  /* bytes of the pool block's cached alias, 0 when uncached (graphics set) */
    };
    void *block;             /* the aligned block in use, 0 when free */
};

/* `alignment` is a power of two, at least 4. Returns 0 when the owner already
 * holds a block, the request is invalid, or neither source has room. */
void *FM_MemoryRuntime_acquire(struct FM_MemoryRuntime *memory,
                               unsigned int bytes, unsigned int alignment);
void FM_MemoryRuntime_release(struct FM_MemoryRuntime *memory, void *block);

#endif
