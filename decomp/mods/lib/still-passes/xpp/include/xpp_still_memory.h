#ifndef FM_XPP_STILL_MEMORY_H
#define FM_XPP_STILL_MEMORY_H
#include "xpp_still.h"
#include "fm_xpp_still_looks.h"

/* A place for each look the chain can have. */
enum { FM_XPP_STILL_MEMORY_PASSES = FM_XPP_STILL_PLACES };
struct FM_XppStillMemory {
    unsigned int bytes;
    unsigned int offsets[FM_XPP_STILL_MEMORY_PASSES];
};

/* What the body gives the passes: `scratch` they share, one after another, and `capacity` for it and every pass's
 * own tables together (0: this body lends no tables). The build refuses an image whose linked passes do not fit
 * (decomp/tools/mod_memory_plan.py, still_refusal), so no photo is short of memory. */
struct FM_XppStillArenaPlan { unsigned int scratch, capacity; };
extern const struct FM_XppStillArenaPlan FM_XppStillArena_plan;
#ifdef __arm__
/* mod_memory_plan.py reads these from the linked image. */
_Static_assert(__builtin_offsetof(FM_StillFeature, pass) == 0 && __builtin_offsetof(FM_StillFeature, table_bytes) == 28 &&
               __builtin_offsetof(FM_StillPass, scratch) == 12 && __builtin_offsetof(FM_StillPass, scratch_count) == 16 &&
               __builtin_offsetof(FM_StillScratchSpec, bytes) == 0 && sizeof(FM_StillScratchSpec) == 20,
               "STILL_LAYOUT in decomp/tools/mod_memory_plan.py");
#endif

/* One target-selected reservation contains shared fused-walk scratch followed
 * by each active pass's private workspace. No storage is held while idle. */
int FM_XppStillMemory_layout(const FM_StillFeature *const *passes,
    unsigned int count, unsigned int active, unsigned int scratch_bytes,
    struct FM_XppStillMemory *memory);
void FM_XppStillMemory_bind(const FM_StillFeature *const *passes,
    unsigned int count, unsigned int active,
    const struct FM_XppStillMemory *memory, unsigned char *base);
#endif
