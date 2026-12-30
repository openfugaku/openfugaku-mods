#ifndef FM_NATIVE_HEAP_OBSERVER_H
#define FM_NATIVE_HEAP_OBSERVER_H

/* Diagnostic observer for the caller's allocation window. Called after a
 * successful allocation and before releasing a block, on the allocating task.
 * Install only while the heap is idle. The observer must not allocate. */
typedef void (*FM_NativeHeapObserver)(void *block, unsigned int bytes, int released);
void FM_Memory_observeNativeHeap(FM_NativeHeapObserver observer);

#endif
