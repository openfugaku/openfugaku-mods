#ifndef FM_GL_H
#define FM_GL_H

#include "fm_gl_errors.h"

struct FM_OffsetAllocator;
struct FM_TLSF;
struct FM_AllocatorStats;
struct egl_configuration;
struct graphics_native_record;

/* Instances that stand in for the stock allocators; 0 keeps that stock one. */
struct FM_GLAllocators {
    struct FM_OffsetAllocator *graphics_heap;  /* graphics_allocate_locked */
    struct FM_TLSF *native_memory;             /* graphics_native_memory */
};

struct thread_view {
    unsigned char opaque[0x18];
    void *commands;
    unsigned char opaque_1c[0x20];
    unsigned int command_capacity;
    struct graphics_buffer_mapping *command_mapping;
};

struct FM_GLContextConfig {
    unsigned int depth_bits;
    unsigned int command_bytes;   /* ES command ring; today 0x50000 */
    struct FM_GLAllocators allocators;
};

struct FM_GLContext {             /* caller storage, X70_SHARED */
    struct FM_GLContextConfig config;
    unsigned int display;         /* stock EGL display handle */
    struct egl_configuration *configuration;
    void *egl_context;
    struct FM_GLContext *next;    /* the device's live contexts */
    /* Private state owned by lib/gl. */
    void *thread;
    struct graphics_buffer_mapping *command_buffer;
    unsigned int depth_bits, stencil_bits;
};

struct FM_GLTarget {
    struct FM_GLContext *context;
    struct graphics_native_record *native;
    void *surface;                /* EGL pixmap surface */
    unsigned int *pixels;         /* uncached */
    unsigned int width, height;
    unsigned int allocation;
};

struct FM_GLBinding { unsigned int api, display; void *draw, *read, *context; };

/* VGLIB task. The first live context takes the thread's ES command mapping;
 * the last one destroyed releases it. */
int FM_GLContext_create(struct FM_GLContext *context, const struct FM_GLContextConfig *config);
int FM_GLContext_destroy(struct FM_GLContext *context);   /* its targets first */
/* A pixmap surface over caller pixels, its native record modeled on a stock
 * pixmap (the override use moves here unchanged). */
int FM_GLTarget_create(struct FM_GLTarget *target, struct FM_GLContext *context,
                       unsigned int *pixels, unsigned int width, unsigned int height,
                       const void *stock_pixmap);
int FM_GLTarget_destroy(struct FM_GLTarget *target);
/* Save the calling binding, make context current on target, and route the
 * calling task's stock graphics allocations to the context's allocators.
 * Unbind restores the saved binding and ends the routing. Not nested. */
int FM_GLContext_bind(struct FM_GLContext *context, struct FM_GLTarget *target,
                      struct FM_GLBinding *saved);
int FM_GLContext_unbind(struct FM_GLContext *context, const struct FM_GLBinding *saved);
/* Queue job on the VGLIB task; up to 8 pending, from any task. 0 or -1. */
int FM_GL_post(void (*job)(void *), void *argument);
/* Drain the posted jobs; the display posts this to the compositor slot. */
void FM_GL_dispatch(void *argument);

/* The device's live contexts, newest first (lib/gl/context.c). */
struct FM_GLContext *FM_GLContext_live(void);
/* Route the calling task's stock graphics allocations to a context's
 * allocators until unbind (lib/gl/memory.c). Not nested. */
int FM_GLContext_route(const struct FM_GLAllocators *allocators);
void FM_GLContext_unroute(void);
/* Register a context's allocator pair for release routing, for a context
 * that manages its own EGL state (lib/gl-display). A pair stays registered
 * after its context or display closes: the allocator memory outlives every
 * stock object allocated from it, and releases arrive after teardown. 0, or
 * -1 when full. */
int FM_GLContext_registerAllocators(const struct FM_GLAllocators *allocators);
/* The context's allocator statistics; zero when it has no such allocator. */
void FM_GLContext_memory(const struct FM_GLContext *context,
                         struct FM_AllocatorStats *graphics_heap,
                         struct FM_AllocatorStats *native_memory);

#endif
