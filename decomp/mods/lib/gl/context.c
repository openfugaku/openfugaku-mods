#include "x70mod.h"
#include "api.h"
#include "fm_gl.h"
#include "x70_egl.h"
#include "x70_gles.h"
#include "graphics/openvg/vglib/render_state.h"
#include "graphics/backend/graphics_native_extra.h"
#include "graphics/gles/egl_current_binding.h"
#include "graphics/gles/gles_resource.h"
#include <string.h>

extern unsigned int graphics_allocate_locked(unsigned int bytes, unsigned int alignment);
extern void graphics_release_heap_address(unsigned int address);
extern struct egl_runtime *egl_get_runtime(void);
extern struct egl_binding_display *egl_find_native_display(struct egl_runtime *, unsigned int);
extern int egl_registry_contains(struct egl_registry *, void *);

typedef char thread_view_mapping_offset[
    __builtin_offsetof(struct thread_view, command_mapping) == 0x40 ? 1 : -1];

static struct FM_GLContext *contexts;
static struct FM_GLContext *mapping_owner;
static unsigned int live_contexts;

struct FM_GLContext *FM_GLContext_live(void)
{
    return contexts;
}

static void save_binding(struct FM_GLBinding *b)
{
    b->api = egl_query_api();
    b->display = egl_get_current_display_handle();
    b->context = (void *)egl_query_current_backend_value();
    b->draw = egl_get_current_surface_handle(EGL_DRAW);
    b->read = egl_get_current_surface_handle(EGL_READ);
}

static int restore_binding(const struct FM_GLBinding *b)
{
    if (!egl_bind_client_api((int)b->api)) return -1;
    if (b->display && !egl_make_current(b->display, b->draw, b->read, b->context))
        return -1;
    return 0;
}

int FM_GLContext_create(struct FM_GLContext *context,
                        const struct FM_GLContextConfig *config)
{
    const int attributes[] = {
        EGL_SURFACE_TYPE, EGL_PIXMAP_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0,
        EGL_DEPTH_SIZE, (int)(config ? config->depth_bits : 0),
        EGL_STENCIL_SIZE, 0, EGL_NONE
    };
    const int context_attributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, 1, 0x3ffc, 1,
        0x3ffd, (int)(config && config->command_bytes ? config->command_bytes : 0x50000),
        0x3ffe, 0x20000, EGL_NONE,
    };
    int count = 0, value = 0;
    if (!context) return FM_GL_ERROR_SESSION_BUSY;
    memset(context, 0, sizeof *context);
    if (config) context->config = *config;
    if (!context->config.command_bytes) context->config.command_bytes = 0x50000;
    if (FM_GLContext_registerAllocators(&context->config.allocators) < 0)
        return FM_GL_ERROR_ROUTE_TABLE_FULL;
    context->display = (unsigned int)render_state.egl_display;
    if (gles_backend_initialize() != 1) return FM_GL_ERROR_GLES_BACKEND_INIT;
    if (!egl_bind_client_api(EGL_OPENGL_ES_API)) return FM_GL_ERROR_BIND_GLES_API;
    if (!egl_choose_configurations(context->display, attributes,
                                   &context->configuration, 1, &count) || count != 1)
        return FM_GL_ERROR_EGL_CONFIGURATION;
    if (egl_query_configuration(context->display, context->configuration,
                                EGL_DEPTH_SIZE, &value))
        context->depth_bits = (unsigned int)value;
    if (egl_query_configuration(context->display, context->configuration,
                                EGL_STENCIL_SIZE, &value))
        context->stencil_bits = (unsigned int)value;
    context->egl_context = egl_create_client_context(
        context->display, context->configuration, 0, context_attributes);
    if (!context->egl_context) return FM_GL_ERROR_CONTEXT_ALLOC;
    context->next = contexts;
    contexts = context;
    ++live_contexts;
    return 0;
}

int FM_GLTarget_create(struct FM_GLTarget *target, struct FM_GLContext *context,
                       unsigned int *pixels, unsigned int width, unsigned int height,
                       const void *stock_pixmap)
{
    const struct graphics_native_record *stock = stock_pixmap;
    struct graphics_native_record *record;
    unsigned int allocation;
    void *surface;
    if (!target || !context || !pixels || !width || !height || !stock)
        return FM_GL_ERROR_INVALID_RENDER_TARGET;
    memset(target, 0, sizeof *target);
    allocation = (unsigned int)pixels & 0x3fffffffU;
    record = graphics_native_create_record(0, width, height, stock->selector);
    if (!record) return FM_GL_ERROR_NATIVE_RECORD_ALLOC;
    record->reserved_08[0] = allocation;
    record->reserved_08[1] = 0;
    record->reserved_14[0] = record->reserved_14[1] = 0;
    record->value = (unsigned int)pixels;
    graphics_enable_allocation_override((void *)allocation);
    surface = egl_create_pixmap_surface(context->display, context->configuration,
                                        record, 0);
    graphics_disable_allocation_override();
    if (!surface) {
        graphics_native_destroy_record(0, record);
        return FM_GL_ERROR_PIXMAP_SURFACE_ALLOC;
    }
    target->context = context;
    target->native = record;
    target->surface = surface;
    target->pixels = pixels;
    target->width = width;
    target->height = height;
    target->allocation = allocation;
    return 0;
}

int FM_GLTarget_destroy(struct FM_GLTarget *target)
{
    struct FM_GLContext *context;
    struct egl_binding_display *display;
    int error = 0;
    if (!target || !target->context) return 0;
    context = target->context;
    display = egl_find_native_display(egl_get_runtime(), context->display);
    if (target->surface && display && display->configuration.initialized &&
        egl_registry_contains(&display->surfaces, target->surface)) {
        if (!egl_destroy_registered_surface(context->display, target->surface))
            error = FM_GL_ERROR_DESTROY_PIXMAP_SURFACE;
    }
    if (target->native) graphics_native_destroy_record(0, target->native);
    memset(target, 0, sizeof *target);
    return error;
}

int FM_GLContext_destroy(struct FM_GLContext *context)
{
    struct egl_binding_display *display;
    struct thread_view *thread;
    int context_live, error = 0;
    struct FM_GLContext **link;
    if (!context) return 0;
    display = egl_find_native_display(egl_get_runtime(), context->display);
    context_live = display && display->configuration.initialized &&
        context->egl_context && egl_registry_contains(&display->contexts,
                                                       context->egl_context);
    if (context_live) {
        if (!egl_make_current(context->display, 0, 0, 0))
            error = FM_GL_ERROR_UNBIND_PRIVATE_CONTEXT;
        if (!egl_destroy_registered_context(context->display, context->egl_context)) {
            if (!error) error = FM_GL_ERROR_DESTROY_CONTEXT;
        }
    }
    for (link = &contexts; *link; link = &(*link)->next)
        if (*link == context) {
            *link = context->next;
            break;
        }
    if (live_contexts) --live_contexts;
    thread = context->thread;
    if (context_live && !live_contexts && thread &&
        thread == gles_device_get_backend_object() && thread->command_mapping) {
        graphics_release_buffer_mapping(thread->command_mapping);
        thread->command_mapping = 0;
        thread->command_capacity = 0;
    }
    if (mapping_owner == context) mapping_owner = 0;
    memset(context, 0, sizeof *context);
    return error;
}

int FM_GLContext_bind(struct FM_GLContext *context, struct FM_GLTarget *target,
                      struct FM_GLBinding *saved)
{
    struct thread_view *thread;
    if (!context || !target || !saved || target->context != context ||
        !target->surface)
        return FM_GL_ERROR_INVALID_RENDER_TARGET;
    thread = gles_device_get_backend_object();
    if (!thread) return FM_GL_ERROR_NO_VGLIB_THREAD;
    if (context->thread && context->thread != thread)
        return FM_GL_ERROR_VGLIB_THREAD_MISMATCH;
    if (!context->thread) {
        if ((thread->command_mapping || thread->command_capacity) &&
            !mapping_owner)
            return FM_GL_ERROR_COMMAND_MAPPING_OCCUPIED;
        context->thread = thread;
        if (!mapping_owner) mapping_owner = context;
    }
    save_binding(saved);
    if (!egl_bind_client_api(EGL_OPENGL_ES_API)) return FM_GL_ERROR_BIND_GLES_API;
    if (egl_query_current_backend_value())
        return FM_GL_ERROR_GLES_BACKEND_NOT_CURRENT;
    if (!egl_make_current(context->display, target->surface, target->surface,
                          context->egl_context))
        return FM_GL_ERROR_BIND_PIXMAP_SURFACE;
    if (thread->command_mapping) {
        if (context->command_buffer &&
            context->command_buffer != thread->command_mapping)
            return FM_GL_ERROR_COMMAND_MAPPING_CHANGED;
        context->command_buffer = thread->command_mapping;
    }
    if (FM_GLContext_route(&context->config.allocators) < 0)
        return FM_GL_ERROR_ROUTE_TABLE_FULL;
    return 0;
}

int FM_GLContext_unbind(struct FM_GLContext *context, const struct FM_GLBinding *saved)
{
    (void)context;
    FM_GLContext_unroute();
    if (!saved || restore_binding(saved)) return FM_GL_ERROR_RESTORE_OWNER_BINDING;
    return 0;
}

/* One dispatcher drains jobs queued from any task. The display posts it to
 * the compositor's single render slot. */
#define FM_GL_POST_DEPTH 8u
struct fm_gl_posted { void (*job)(void *); void *argument; };
static struct fm_gl_posted jobs[FM_GL_POST_DEPTH];
static unsigned int posted_head, posted_tail;

int FM_GL_post(void (*job)(void *), void *argument)
{
    int token = dispatch_enter_nested_critical();
    int result = -1;
    if (job && posted_tail - posted_head < FM_GL_POST_DEPTH) {
        jobs[posted_tail & (FM_GL_POST_DEPTH - 1u)] =
            (struct fm_gl_posted){job, argument};
        __sync_synchronize();
        ++posted_tail;
        result = 0;
    }
    dispatch_leave_nested_critical(token);
    return result;
}

void FM_GL_dispatch(void *argument)
{
    (void)argument;
    while (posted_head != posted_tail) {
        struct fm_gl_posted entry;
        int token = dispatch_enter_nested_critical();
        entry = jobs[posted_head & (FM_GL_POST_DEPTH - 1u)];
        __sync_synchronize();
        ++posted_head;
        dispatch_leave_nested_critical(token);
        entry.job(entry.argument);
    }
}
