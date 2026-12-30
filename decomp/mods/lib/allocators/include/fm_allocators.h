#ifndef FM_ALLOCATORS_H
#define FM_ALLOCATORS_H

/* uintptr_t without <stdint.h>: a caller's arm32 image must not gain
 * declarations, which would renumber GCC's static-data sections. */
typedef __UINTPTR_TYPE__ uintptr_t;

struct FM_AllocatorStats {
    unsigned int bytes, used, peak_used, live_allocations, failures;
    unsigned int largest_free;
};

struct OffsetAllocator;

struct FM_OffsetAllocatorEntry { uintptr_t address; unsigned int node; };
struct FM_OffsetAllocator {
    struct OffsetAllocator *allocator;
    struct FM_OffsetAllocatorEntry *entries;
    unsigned int entry_mask;
    uintptr_t base;
    unsigned int bytes, unit_shift;
    struct FM_AllocatorStats stats;
};

unsigned int FM_OffsetAllocator_storageBytes(unsigned int max_allocations);
int FM_OffsetAllocator_create(struct FM_OffsetAllocator *allocator, void *storage,
                              unsigned int max_allocations, uintptr_t base,
                              unsigned int bytes, unsigned int unit);
uintptr_t FM_OffsetAllocator_allocate(struct FM_OffsetAllocator *allocator,
                                      unsigned int bytes, unsigned int alignment);
int FM_OffsetAllocator_free(struct FM_OffsetAllocator *allocator, uintptr_t address);
void FM_OffsetAllocator_stats(const struct FM_OffsetAllocator *allocator,
                              struct FM_AllocatorStats *stats);

struct FM_TLSF {
    void *tlsf;
    uintptr_t base;
    unsigned int bytes;
    struct FM_AllocatorStats stats;
};

int FM_TLSF_create(struct FM_TLSF *tlsf, uintptr_t base, unsigned int bytes);
int FM_TLSF_contains(const struct FM_TLSF *tlsf, uintptr_t address);
uintptr_t FM_TLSF_allocate(struct FM_TLSF *tlsf, unsigned int bytes,
                           unsigned int alignment);
int FM_TLSF_free(struct FM_TLSF *tlsf, uintptr_t address);
void FM_TLSF_stats(const struct FM_TLSF *tlsf, struct FM_AllocatorStats *stats);

#endif
