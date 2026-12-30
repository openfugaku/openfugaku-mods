#ifndef XPP_STILL_KEPT_H
#define XPP_STILL_KEPT_H

/* Where a pass keeps the tables it builds between shots (held chain). XPP_STILL_KEPT(name, type) defines
 * name_take() and name_give(): the tables, 64-byte aligned, and their return. UI task, or the shot that owns them.
 *
 * XPP_STILL_PASSES_BULK: a buffer the linker places in the bulk region, only in a build that has the pass. A take is
 * never refused. Any other body: stock's heap, whose take can be refused (0). */
#ifdef XPP_STILL_PASSES_BULK
#include "x70mod.h"

#define XPP_STILL_KEPT_PLACED 1
#define XPP_STILL_KEPT(name, type) \
    static type name##_kept X70_DATA_REGION_LATE(name##_kept) __attribute__((aligned(64))); \
    static type *name##_take(void) { return &name##_kept; } \
    static void name##_give(type *kept) { (void)kept; }
#else
#include <stddef.h>
#include <stdint.h>

extern void *malloc(unsigned int bytes);    /* stock dlmalloc, task context */
extern void free(void *block);

#define XPP_STILL_KEPT_PLACED 0
#define XPP_STILL_KEPT(name, type) \
    static void *name##_block; \
    static type *name##_take(void) \
    { \
        name##_block = malloc(sizeof(type) + 63u); \
        return name##_block ? (type *)(((uintptr_t)name##_block + 63u) & ~(uintptr_t)63u) : NULL; \
    } \
    static void name##_give(type *kept) \
    { \
        void *block = name##_block; \
        (void)kept; \
        name##_block = NULL; \
        free(block); \
    }
#endif

#endif
