#ifndef FM_OFFSET_ALLOCATOR_REFERENCE_H
#define FM_OFFSET_ALLOCATOR_REFERENCE_H

#define OFFSET_ALLOCATOR_IMPLEMENT
#define OFFSET_ALLOCATOR_API_DECL static __attribute__((unused))
#define OFFSET_ALLOCATOR_API_IMPL static __attribute__((unused))
#include "../private/offsetAllocator.h"
#undef OFFSET_ALLOCATOR_IMPLEMENT
#undef OFFSET_ALLOCATOR_API_IMPL
#undef OFFSET_ALLOCATOR_API_DECL

#endif
