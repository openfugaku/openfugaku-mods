#ifndef FM_MEMORY_H
#define FM_MEMORY_H

enum FM_MemoryView {
    FM_MEMORY_UNCACHED,
    FM_MEMORY_CACHED,
};

enum FM_MemoryShare {
    FM_MEMORY_PRIVATE,              /* the calling core's own fastest view */
    FM_MEMORY_OTHER_CORE,
    FM_MEMORY_DEVICE,
};

struct FM_MemoryBlock {
    void *address;                  /* 0 when nothing fits */
    unsigned int bytes;
    enum FM_MemoryView view;
};

typedef void (*FM_MemoryHeapRelease)(void *block);

struct FM_MemoryBlock FM_Memory_reserveSession(unsigned int bytes,
                                               unsigned int alignment,
                                               enum FM_MemoryShare share);
/* A block lent from memory stock owns (the XP5 graphics pool), held only while one job runs:
 * the caller releases it when the job ends. Address 0 where the body has no such source. */
struct FM_MemoryBlock FM_Memory_reserveLease(unsigned int bytes,
                                             unsigned int alignment,
                                             enum FM_MemoryShare share);
struct fm_memory_place;
/* A planned buffer (FM_PLAN_RESERVE_SESSION, fm_memory_plan.h): the first of
 * its `count` places that is free. A provider the build places nothing for
 * reserves it as FM_Memory_reserveSession does. */
struct FM_MemoryBlock FM_Memory_reservePlanned(struct fm_memory_place *places,
                                               unsigned int count,
                                               unsigned int bytes,
                                               unsigned int alignment,
                                               enum FM_MemoryShare share);
void FM_Memory_release(struct FM_MemoryBlock block);
/* The held planned block that starts at storage, in the view it was lent;
 * address 0 when storage is no planned block. */
struct FM_MemoryBlock FM_Memory_plannedBlock(const void *storage);

/* Planned borrows refused because the code broke its declaration. */
enum FM_MemoryPlanFault {
    FM_MEMORY_PLAN_OK,
    FM_MEMORY_PLAN_UNPLACED,        /* the build wrote no address */
    FM_MEMORY_PLAN_SIZE,            /* larger or stricter than declared */
    FM_MEMORY_PLAN_COUNT,           /* every declared instance is held */
    FM_MEMORY_PLAN_SHARED,          /* a buffer declared never held with it is held */
    FM_MEMORY_PLAN_IMAGE,           /* its place is inside the linked image */
};
struct FM_MemoryPlanFaults {
    unsigned int count;             /* since power-on */
    enum FM_MemoryPlanFault first;  /* the first one, its place and the holder in its way */
    unsigned int place;
    unsigned int holder;
};
void FM_Memory_planFaults(struct FM_MemoryPlanFaults *out);

/* 1 when [start, start + bytes) lies inside block, and block is a session
 * block this provider lent for device sharing (FM_MEMORY_DEVICE) that is
 * still held: neither released nor withheld. A lease never is. */
int FM_Memory_holds(struct FM_MemoryBlock block, const void *start, unsigned int bytes);
/* Withholds a held device block for the rest of the power-on session, as
 * after a device was stopped while it could still be writing the block:
 * releasing it then does nothing, its bytes are never lent again, and
 * FM_Memory_holds no longer answers 1 for it. 1 when the block is withheld
 * now (including by an earlier call), 0 when it is not a held device block. */
int FM_Memory_withhold(struct FM_MemoryBlock block);

struct FM_MemoryAvailability {
    unsigned int free_bytes;
    unsigned int largest_free_bytes;
};
/* 1 when the provider can estimate, 0 when it cannot say. */
int FM_Memory_available(struct FM_MemoryAvailability *out);

void *FM_Memory_heapAllocate(unsigned int bytes);
void FM_Memory_heapFree(void *block);
/* The body's startup wiring registers its heap's release. */
void FM_Memory_setHeapRelease(FM_MemoryHeapRelease release);
/* Startup wiring calls this at drain: every live heap block is released. */
void FM_Memory_teardown(void);

/* Canary words over the provider's free memory and the image's unused tail.
 * Something other than an owner storing into them is counted here. */
struct FM_MemoryGuard {
    unsigned int guarded_bytes;     /* bytes under canary words now */
    unsigned int checked_words;     /* canary words read since the guard was armed */
    unsigned int damaged_words;     /* changed canary words in free memory now */
    unsigned int reserved_damaged;  /* changed words found in blocks as they were lent */
    void *first_damaged;            /* the first changed word seen: physical address */
    unsigned int found;             /* the value found there */
};
/* Fills the canary once; later calls do nothing. 1 when the provider guards
 * its free memory, 0 when it has none to guard. */
int FM_Memory_guardFree(void);
/* Reads every guarded canary word and fills *out. 0 while unguarded. */
int FM_Memory_checkFree(struct FM_MemoryGuard *out);

struct FM_MemoryCapabilities {
    unsigned char uncached_view;
    unsigned char coherent_cores;
};
const struct FM_MemoryCapabilities *FM_Memory_capabilities(void);

#endif
