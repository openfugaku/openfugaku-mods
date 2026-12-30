#include "include/x70_icons.h"
#include "x70mod.h"

#ifdef __arm__
#define ICON_STYLE_SHARED X70_SHARED
#else
#define ICON_STYLE_SHARED
#endif

#define OUTLINE_ID_BASE 0xfc000000u
static ICON_STYLE_SHARED struct { unsigned int source, width; } outlines[X70_VECTORS_MAX];
static ICON_STYLE_SHARED unsigned int outline_count;

unsigned int x70_icons_outline_id(unsigned int source, unsigned int width)
{
    unsigned int i;
    if (source >> 24 != 0xfeu || !width || width > 384u) return 0;
    for (i = 0; i < outline_count; ++i)
        if (outlines[i].source == source && outlines[i].width == width)
            return OUTLINE_ID_BASE + i + 1u;
    if (i == X70_VECTORS_MAX) return 0;
    outlines[i].source = source;
    outlines[i].width = width;
    __sync_synchronize();
    outline_count = i + 1u;
    return OUTLINE_ID_BASE + i + 1u;
}

unsigned int x70_icons_outline_source(unsigned int id)
{
    unsigned int index = id - OUTLINE_ID_BASE - 1u;
    return index < outline_count ? outlines[index].source : 0;
}

unsigned int x70_icons_outline_width(unsigned int id)
{
    unsigned int index = id - OUTLINE_ID_BASE - 1u;
    return index < outline_count ? outlines[index].width : 0;
}
