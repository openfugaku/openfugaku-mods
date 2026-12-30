#ifndef FM_XPP_STILL_BINDING_H
#define FM_XPP_STILL_BINDING_H

#include "target/fm_still_link.h"
#include "../../include/fm_still_feature.h"

/* The stock request or shot record behind a shot, for code that still reads it. */
typedef struct {
    FM_StillOrigin origin;
    const unsigned char *request;
    const unsigned int *channel; /* stock request channel, NULL at a resize seam */
    const unsigned char *capture_record; /* stock shot record at a resize seam */
} FM_XppStillSource;

static inline const FM_XppStillSource *FM_XppStillSourceOf(const FM_StillShot *shot)
{
    return shot->source;
}

/* FM_StillFeature.storage: the pass works in the shared effect arena (its
 * narrow part, also the wide part, or the tables part). */
enum {
    XPP_STILL_ARENA = 4u,
    XPP_STILL_ARENA_WIDE = 8u,
};

/* What a pass takes, for the chain. The scratch a pass declares is lent from
 * the arena; an X-Processor 4 body that does not declare XPP_STILL_PASSES_BULK
 * still takes it from stock's heap at the shot (XPP_STILL_SCRATCH_ON_HEAP).
 * That fact also places the tables kept between photos (held/heap,
 * target/xpp_still_kept.h). XPP_STILL_ARENA_BULK alone places the arena only. */
#if defined(XPP_STILL_PASSES_BULK) && !defined(XPP_STILL_ARENA_BULK)
#error "XPP_STILL_PASSES_BULK lends the passes the arena's memory: it needs XPP_STILL_ARENA_BULK"
#endif
#if defined(XP4_TARGET) && !defined(XPP_STILL_PASSES_BULK)
#define XPP_STILL_SCRATCH_ON_HEAP 1
#endif
static inline uint32_t FM_XppStillStorage(const FM_StillFeature *feature)
{
#ifdef XPP_STILL_SCRATCH_ON_HEAP
    return feature->storage;
#else
    return feature->storage | (feature->pass->scratch_count ? (uint32_t)XPP_STILL_ARENA : 0u);
#endif
}

#endif
