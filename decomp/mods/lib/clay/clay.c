/* The single Clay implementation unit for every mod in a build. Clay is
 * Nic Barker's layout library; repos/clay pins our fork, which adds
 * compositor layers. Its zlib license is repos/clay/LICENSE.md. */
#ifndef CLAY_ENABLE_DEBUG_VIEW
#define CLAY_DISABLE_DEBUG_VIEW
#endif
/* Clay's AArch64 hash reads byte strings through aligned uint64_t pointers. */
#if defined(__aarch64__) && !defined(CLAY_DISABLE_SIMD)
#define CLAY_DISABLE_SIMD
#endif
#define CLAY_IMPLEMENTATION
#include "clay.h"

#include "x70_clay.h"

void x70_clay_forget_element_ids(void)
{
    Clay_Context *context = Clay_GetCurrentContext();
    for (int32_t i = 0; i < context->layoutElementsHashMap.capacity; ++i)
        context->layoutElementsHashMap.internalArray[i] = -1;
    context->layoutElementsHashMapInternal.length = 0;
    context->layoutElementsHashMapFreeList.length = 0;
    /* Focal owns scroll positions; Clay's per-element clip records belong to
     * the independent pass just discarded with its element IDs. */
    context->scrollContainerDatas.length = 0;
}

uint32_t x70_clay_enclosing_layer(void)
{
    Clay_Context *context = Clay_GetCurrentContext();
    return context->openLayoutElementStack.length > 1 ? Clay__GetParentElement()->layerId : 0;
}
