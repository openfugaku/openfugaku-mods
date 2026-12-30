/* Per-context stock graphics allocation routing.
 *
 * A bound context lends its own allocator instances to the calling task's
 * stock graphics allocations. Releases are matched by address against the
 * live contexts, so they need no binding. Both allocators keep their records
 * in cached memory and the two cores' L1 caches are not coherent, so only
 * core 0 is served; core 1 keeps the stock heaps. */
#include "x70mod.h"
#include "api.h"
#include "fm_gl.h"
#include "fm_allocators.h"
#include "graphics/backend/graphics_native_extra.h"
#include "platform/osal/dispatch_state.h"

extern struct graphics_native_memory graphics_native_memory;
extern struct dispatch_methods *dispatch_interfaces[];
extern int graphics_physical_to_virtual(int address);

#define GL_ROUTES 4
#define GL_ALLOCATOR_SETS 4

struct gl_route {
    unsigned int task;
    struct FM_GLAllocators allocators;
};
static struct gl_route routes[GL_ROUTES];
static struct FM_GLAllocators allocator_sets[GL_ALLOCATOR_SETS];

static int graphics_heap_contains(uintptr_t address)
{
    struct FM_GLContext *context;
    int index;
    for (context = FM_GLContext_live(); context; context = context->next) {
        struct FM_OffsetAllocator *allocator = context->config.allocators.graphics_heap;
        if (allocator && address >= allocator->base &&
            address - allocator->base < allocator->bytes) return 1;
    }
    for (index = 0; index < GL_ALLOCATOR_SETS; ++index) {
        struct FM_OffsetAllocator *allocator = allocator_sets[index].graphics_heap;
        if (allocator && address >= allocator->base &&
            address - allocator->base < allocator->bytes) return 1;
    }
    return 0;
}

/* Stock maps only its own graphics heap to the uncached alias. A buffer from
 * a context's arena heap needs the same alias, or every consumer of its
 * virtual address writes to zero. */
int FM_GLContext_physicalToVirtual(int address)
{
    uintptr_t physical = (uintptr_t)address & ~(uintptr_t)0x40000000u;
    if (graphics_heap_contains(physical)) return (int)(physical | 0x40000000u);
    return graphics_physical_to_virtual(address);
}

int FM_GLContext_registerAllocators(const struct FM_GLAllocators *allocators)
{
    int index;
    if (!allocators || (!allocators->graphics_heap && !allocators->native_memory))
        return 0;
    for (index = 0; index < GL_ALLOCATOR_SETS; ++index) {
        if (allocator_sets[index].graphics_heap == allocators->graphics_heap &&
            allocator_sets[index].native_memory == allocators->native_memory) return 0;
        if (!allocator_sets[index].graphics_heap && !allocator_sets[index].native_memory) {
            allocator_sets[index] = *allocators;
            return 0;
        }
    }
    return -1;
}

static int on_core_zero(void)
{
    return dispatch_interfaces[0]->current_interface() == 0;
}

static struct FM_GLAllocators *route_for_calling_task(void)
{
    unsigned int task;
    int index;
    if (!on_core_zero()) return 0;
    task = (unsigned int)dispatch_current_task();
    for (index = 0; index < GL_ROUTES; ++index)
        if (routes[index].task == task) return &routes[index].allocators;
    return 0;
}

int FM_GLContext_route(const struct FM_GLAllocators *allocators)
{
    unsigned int task = (unsigned int)dispatch_current_task();
    int index, free = -1;
    for (index = 0; index < GL_ROUTES; ++index) {
        if (routes[index].task == task) {
            routes[index].allocators = *allocators;
            return 0;
        }
        if (!routes[index].task && free < 0) free = index;
    }
    if (free < 0) return -1;
    routes[free].task = task;
    routes[free].allocators = *allocators;
    return 0;
}

void FM_GLContext_unroute(void)
{
    unsigned int task = (unsigned int)dispatch_current_task();
    int index;
    for (index = 0; index < GL_ROUTES; ++index)
        if (routes[index].task == task) {
            routes[index].task = 0;
            routes[index].allocators = (struct FM_GLAllocators){0};
            return;
        }
}

static uintptr_t allocate_graphics(struct FM_OffsetAllocator *allocator,
                                   unsigned int bytes, unsigned int alignment)
{
    int token = dispatch_enter_nested_critical();
    uintptr_t address = FM_OffsetAllocator_allocate(allocator, bytes,
                                                    0u - alignment);
    dispatch_leave_nested_critical(token);
    return address;
}

/* graphics_allocate_locked's replacement. The stock alignment argument is a
 * negative mask; a routed failure returns 0 instead of the stock heap. */
unsigned int FM_GLContext_graphicsAllocate(unsigned int bytes,
                                           unsigned int alignment)
{
    struct FM_GLAllocators *allocators = route_for_calling_task();
    if (!allocators || !allocators->graphics_heap)
        return graphics_allocate_locked(bytes, alignment);
    return (unsigned int)allocate_graphics(allocators->graphics_heap, bytes,
                                           alignment);
}

/* graphics_release_heap_address's replacement: the live context whose
 * graphics heap returned the address frees it, otherwise stock. */
void FM_GLContext_graphicsRelease(unsigned int address)
{
    struct FM_GLContext *context;
    int index;
    int token;
    if (!on_core_zero()) {
        graphics_release_heap_address(address);
        return;
    }
    for (context = FM_GLContext_live(); context; context = context->next) {
        struct FM_OffsetAllocator *allocator = context->config.allocators.graphics_heap;
        int freed;
        if (!allocator) continue;
        token = dispatch_enter_nested_critical();
        freed = FM_OffsetAllocator_free(allocator, address);
        dispatch_leave_nested_critical(token);
        if (!freed) return;
        /* The address is still in this heap: a repeat release is already
         * done, and stock must never see arena memory. */
        if (address >= allocator->base &&
            address - allocator->base < allocator->bytes) return;
    }
    for (index = 0; index < GL_ALLOCATOR_SETS; ++index) {
        struct FM_OffsetAllocator *allocator = allocator_sets[index].graphics_heap;
        int freed;
        if (!allocator) continue;
        token = dispatch_enter_nested_critical();
        freed = FM_OffsetAllocator_free(allocator, address);
        dispatch_leave_nested_critical(token);
        if (!freed) return;
        if (address >= allocator->base &&
            address - allocator->base < allocator->bytes) return;
    }
    graphics_release_heap_address(address);
}

/* graphics_native_memory.allocate's replacement: a cached address from the
 * context's TLSF instance, otherwise the stock main-heap allocation. */
void *FM_GLContext_nativeAllocate(unsigned int bytes)
{
    struct FM_GLAllocators *allocators = route_for_calling_task();
    uintptr_t address;
    int token;
    if (!allocators || !allocators->native_memory)
        return graphics_allocate(bytes);
    token = dispatch_enter_nested_critical();
    address = FM_TLSF_allocate(allocators->native_memory, bytes, 8);
    dispatch_leave_nested_critical(token);
    return (void *)address;
}

/* graphics_native_memory.release's replacement. */
void FM_GLContext_nativeRelease(void *allocation)
{
    struct FM_GLContext *context;
    int index;
    int token;
    if (!on_core_zero()) {
        graphics_free(allocation);
        return;
    }
    for (context = FM_GLContext_live(); context; context = context->next) {
        struct FM_TLSF *allocator = context->config.allocators.native_memory;
        if (!allocator) continue;
        if (!FM_TLSF_contains(allocator, (uintptr_t)allocation)) continue;
        token = dispatch_enter_nested_critical();
        FM_TLSF_free(allocator, (uintptr_t)allocation);
        dispatch_leave_nested_critical(token);
        return;
    }
    for (index = 0; index < GL_ALLOCATOR_SETS; ++index) {
        struct FM_TLSF *allocator = allocator_sets[index].native_memory;
        if (!allocator) continue;
        if (!FM_TLSF_contains(allocator, (uintptr_t)allocation)) continue;
        token = dispatch_enter_nested_critical();
        FM_TLSF_free(allocator, (uintptr_t)allocation);
        dispatch_leave_nested_critical(token);
        return;
    }
    graphics_free(allocation);
}

void FM_GLContext_memory(const struct FM_GLContext *context,
                         struct FM_AllocatorStats *graphics_heap,
                         struct FM_AllocatorStats *native_memory)
{
    if (!context) return;
    if (graphics_heap) {
        if (context->config.allocators.graphics_heap)
            FM_OffsetAllocator_stats(context->config.allocators.graphics_heap,
                                     graphics_heap);
        else
            *graphics_heap = (struct FM_AllocatorStats){0};
    }
    if (native_memory) {
        if (context->config.allocators.native_memory)
            FM_TLSF_stats(context->config.allocators.native_memory, native_memory);
        else
            *native_memory = (struct FM_AllocatorStats){0};
    }
}

/* The only stock callers of these two functions (plan, "Stock graphics
 * allocation"); both ordinals of each caller. */
FM_HOOK_CALL(graphics_allocate_image_mapping, graphics_allocate_locked, 1,
              FM_GLContext_graphicsAllocate);
FM_HOOK_CALL(graphics_allocate_image_mapping, graphics_allocate_locked, 2,
              FM_GLContext_graphicsAllocate);
FM_HOOK_CALL(graphics_allocate_buffer_mapping, graphics_allocate_locked, 1,
              FM_GLContext_graphicsAllocate);
FM_HOOK_CALL(vglib_convert_image_buffer, graphics_allocate_locked, 1,
              FM_GLContext_graphicsAllocate);
FM_HOOK_CALL(vglib_convert_image_buffer, graphics_allocate_locked, 2,
              FM_GLContext_graphicsAllocate);
FM_HOOK_CALL(graphics_release_buffer_mapping, graphics_release_heap_address, 1,
              FM_GLContext_graphicsRelease);
FM_HOOK_CALL(graphics_release_buffer_mapping, graphics_release_heap_address, 2,
              FM_GLContext_graphicsRelease);
FM_HOOK_CALL(graphics_get_virtual_buffer_address, graphics_physical_to_virtual, 1,
              FM_GLContext_physicalToVirtual);
FM_HOOK_CALL(graphics_map_physical_address, graphics_physical_to_virtual, 1,
              FM_GLContext_physicalToVirtual);
FM_HOOK_CALL(vglib_convert_image_buffer, graphics_release_heap_address, 1,
              FM_GLContext_graphicsRelease);
FM_HOOK_WORD(&graphics_native_memory.allocate, FM_GLContext_nativeAllocate,
              graphics_allocate, FM_PHASE_STARTUP);
FM_HOOK_WORD(&graphics_native_memory.release, FM_GLContext_nativeRelease,
              graphics_free, FM_PHASE_STARTUP);

