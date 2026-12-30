#include "include/x70_vectors.h"
#include "x70mod.h"

#ifdef __arm__
#define VECTOR_CACHE_SHARED X70_SHARED
#else
#define VECTOR_CACHE_SHARED
#endif

#define SHADOW_ID_BASE 0xfd000000u
static VECTOR_CACHE_SHARED struct { unsigned int source, radius_16; } shadows[X70_VECTORS_MAX];
static VECTOR_CACHE_SHARED unsigned int shadow_count;

unsigned int x70_vectors_shadow_id(unsigned int source, float radius)
{
    unsigned int i, radius_16;
    if (!source || source >> 24 == 0xfdu || !(radius > 0.0f && radius <= 16.0f)) return 0;
    radius_16 = (unsigned int)(radius * 16.0f + 0.5f);
    if (!radius_16) return 0;
    for (i = 0; i < shadow_count; ++i)
        if (shadows[i].source == source && shadows[i].radius_16 == radius_16)
            return SHADOW_ID_BASE + i + 1u;
    if (i == X70_VECTORS_MAX) return 0;
    shadows[i].source = source;
    shadows[i].radius_16 = radius_16;
    __sync_synchronize();
    shadow_count = i + 1u;
    return SHADOW_ID_BASE + i + 1u;
}
unsigned int x70_vectors_shadow_source(unsigned int id)
{
    unsigned int index = id - SHADOW_ID_BASE - 1u;
    return index < shadow_count ? shadows[index].source : 0;
}
float x70_vectors_shadow_radius(unsigned int id)
{
    unsigned int index = id - SHADOW_ID_BASE - 1u;
    return index < shadow_count ? (float)shadows[index].radius_16 / 16.0f : 0.0f;
}
unsigned int x70_vectors_shadow_padding(unsigned int id)
{
    float radius = x70_vectors_shadow_radius(id);
    /* The stock Gaussian filter truncates at floor(4 * deviation + 1). */
    return radius > 0.0f ? (unsigned int)(radius * 4.0f + 1.0f) : 0;
}
