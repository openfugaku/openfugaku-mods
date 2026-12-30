/* Private provider for lib/lifetime. Consumers use x70_malloc/calloc/free,
 * which register ownership; never call these provider functions directly. */
extern void *xpp_native_heap_allocate(unsigned int bytes);
extern void xpp_native_heap_release(void *block);

#include "fm_native_heap_observer.h"

static FM_NativeHeapObserver observe;

void FM_Memory_observeNativeHeap(FM_NativeHeapObserver observer)
{
    observe = observer;
}

void *FM_lifetime_heap_allocate(unsigned int bytes)
{
    void *block = xpp_native_heap_allocate(bytes);
    if (block && observe)
        observe(block, bytes, 0);
    return block;
}

void FM_lifetime_heap_free(void *block)
{
    if (block && observe)
        observe(block, 0, 1);
    xpp_native_heap_release(block);
}
