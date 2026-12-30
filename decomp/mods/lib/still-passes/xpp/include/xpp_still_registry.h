#ifndef FM_STILL_XPP_REGISTRY_H
#define FM_STILL_XPP_REGISTRY_H

#include "xpp_still_binding.h"

/* The image's passes in look order. */
static const FM_StillFeature *passes[PASSES];
static FM_StillEntry portable_entries[PASSES];

/* Capture telemetry: the bit each look order keeps in xpp_still_ran, whatever
 * else is linked. An order without one is not published. */
typedef struct { uint16_t order; uint8_t bit; } FM_XppStillBit;

static unsigned int still_bits(const FM_XppStillBit *bits, unsigned int count, unsigned int ran)
{
    unsigned int mask = 0;
    for (unsigned int k = 0; k < PASSES; ++k)
        for (unsigned int i = 0; (ran >> k & 1u) && i < count; ++i)
            if (bits[i].order == passes[k]->order)
                mask |= 1u << bits[i].bit;
    return mask;
}

void FM_XppStillRegister(const FM_StillFeature *feature)
{
    unsigned int at = 0, end = 0;
    if (!feature || !feature->latch)
        return;
    while (end < PASSES && passes[end])
        ++end;
    while (at < end && passes[at]->order < feature->order)
        ++at;
    /* Two passes at one order, or more passes than the chain holds. */
    if (end == PASSES || (at < end && passes[at]->order == feature->order))
        return;
    FM_StillEntry entry = {0};
    FM_StillChain registry = {.provider = &FM_StillXppProvider, .entries = &entry, .capacity = 1};
    if (FM_StillEnroll(&registry, feature) != FM_STILL_REGISTERED)
        return;
    /* The chain latches every pass itself, over all of its one-pass offers. */
    entry.feature = NULL;
    for (; end > at; --end) {
        passes[end] = passes[end - 1];
        portable_entries[end] = portable_entries[end - 1];
    }
    passes[at] = feature;
    portable_entries[at] = entry;
}

#endif
