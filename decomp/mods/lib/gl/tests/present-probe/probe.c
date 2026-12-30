/* Include the production state machine so its private transitions are callable
 * without running EGL or claiming a physical panel model. */
#include "../../../gl-display/frame_schedule.c"
#define GL_DISPLAY_UNCACHED_ALIAS 0x40000000u
#define egl_copy_surface_to_pixmap gl_present_test_egl_boundary
#include "../../../gl-display/display.c"
#undef egl_copy_surface_to_pixmap

X70_SHARED unsigned int gl_present_test_during_flip;
X70_SHARED unsigned int gl_present_test_during_export_events;
X70_SHARED unsigned int gl_present_test_hide_during_copy;
X70_SHARED unsigned int gl_present_test_invalidate_during_copy;
X70_SHARED unsigned int gl_present_test_events[FM_GL_COPY_IRQ + 1];
X70_SHARED unsigned int gl_present_test_finish_count;
X70_SHARED unsigned int gl_present_test_discarded_count;
X70_SHARED unsigned int gl_present_test_copy_result;
X70_SHARED struct surface_copy_payload gl_present_test_export_payload;
static struct FM_GLDisplay test_display;
static struct egl_binding_metadata test_stock_context, test_private_context;
static struct egl_binding_surface test_private_surface;
static struct egl_registry_node test_context_node, test_surface_node;
X70_SHARED unsigned int gl_present_test_inside_draw;

/* The display's own task asks from inside a hidden draw: nothing posts while
 * VGLIB is locked, and what follows goes through the UI task, once. */
void gl_present_test_hidden_asset_requests(void)
{
    current = &test_display;
    gl_visible = 0;
    current->schedule = (struct FM_FrameSchedule){0};
    rendering = 1;
    render_queued = 0;
    begin_render();
    gl_present_test_inside_draw = 1;
    FM_GLDisplay_requestFrame(&test_display);
    FM_GLDisplay_requestFrame(&test_display);
    FM_GLDisplay_deferFrame(&test_display);
    gl_present_test_inside_draw = 0;
    current->outcome = FM_FRAME_EMPTY;
    end_render();
}
void gl_present_test_follow_up(void) { follow_up_poll(); }
void gl_present_test_follow_up_due(void) { follow_up_due(); }
void gl_present_test_follow_up_draw(void) { follow_up_draw(); }

void gl_present_test_requests(void)
{
    current = &test_display;
    FM_GLDisplay_requestFrame(&test_display);
    FM_GLDisplay_requestFrame(&test_display);
}

unsigned int gl_present_test_time(unsigned int outstanding)
{
    current = &test_display;
    output_ms = output_period_ms = 18;
    return FM_GLDisplay_presentationTime(&test_display, outstanding);
}

static int test_prepare(void *context, struct FM_GLDamage *damage) { return 0; }
static void test_finish(void *context) { ++gl_present_test_finish_count; }
static void test_discarded(void *context) { ++gl_present_test_discarded_count; }
static void test_event(void *context, enum FM_GLFrameEvent event)
{
    ++gl_present_test_events[event];
}
void gl_present_test_initialize(unsigned int first, unsigned int second, unsigned int tiled)
{
    current = &test_display;
    gl = (struct gl_session){0};
    gl.view.prepare_draw = test_prepare;
    gl.view.finish_draw = test_finish;
    gl.view.discarded = test_discarded;
    gl.view.frame_event = test_event;
    stats = (struct FM_GLStats){.width = 8, .height = 8, .buffers = 2};
    targets[0] = shown_pixels = (void *)first;
    targets[1] = (void *)second;
    targets[2] = extra_buffer = (void *)tiled;
    flip = output_ms = output_period_ms = output_updating = 0;
    current->schedule = (struct FM_FrameSchedule){0};
    current->follow_up_queued = 0;
    continuous = render_queued = presentation_pending = empty_presentation = 0;
    copy_target_plus1 = 0;
    exporting_target = 0;
    invalidate_exports();
    session_state = FM_GL_RUNNING;
    gl_visible = 1;
    active_damage = (struct FM_GLDamage){.right = 8, .bottom = 8};
}
/* The test substitutes the EGL call here. This is an explicit unrelated
 * copy interrupt and output boundary before EGL's own operation returns. */
int gl_present_test_egl_boundary(unsigned int display, void *surface, void *pixmap)
{
    struct gles_resource resource = {.key = 3};
    struct surface_copy_payload *copy = (void *)resource.reserved_30;
    *copy = (struct surface_copy_payload){
        .source = (unsigned int)targets[2] & 0x3fffffffu,
        .destination = (unsigned int)targets[copy_target_plus1 - 1u] & 0x3fffffffu,
        .width = stats.width, .height = stats.height, .flags = 1,
    };
    submit_export_band(&resource.enabled, 0);
    gl_present_test_export_payload = *copy;
    if (gl_present_test_invalidate_during_copy) invalidate_exports();
    read_gpu_status(0x34, 0);
    output_frame(0, 0);
    gl_present_test_during_flip = flip;
    gl_present_test_during_export_events = gl_present_test_events[FM_GL_EXPORT_DONE];
    if (gl_present_test_hide_during_copy) gl_visible = 0;
    if (gl_present_test_copy_result && gl.view.premultiplied_alpha) {
        struct FM_GLDamage full = {.right = stats.width, .bottom = stats.height};
        export_pixels(targets[copy_target_plus1 - 1u], targets[2], &full);
    }
    return gl_present_test_copy_result;
}
void gl_present_test_premultiplied(void) { gl.view.premultiplied_alpha = 1; }
void gl_present_test_opaque(void) { active_damage.opaque = 1; }
void gl_present_test_retained(void) { export_pixels(targets[1], targets[2], &active_damage); }
void gl_present_test_damage(unsigned int left, unsigned int top, unsigned int right, unsigned int bottom)
{
    active_damage = (struct FM_GLDamage){.left = left, .top = top, .right = right, .bottom = bottom};
}
void gl_present_test_set_copy_result(unsigned int value) { gl_present_test_copy_result = value; }
void gl_present_test_hide_in_copy(void) { gl_present_test_hide_during_copy = 1; }
int gl_present_test_copy(void) { return copy_frame(1, 1); }
unsigned int gl_present_test_free_target(void) { return free_target(); }
unsigned int gl_present_test_flip(void) { return flip; }
void gl_present_test_output(void) { output_frame(0, 0); }
void gl_present_test_continuous(void) { continuous = 1; }

void gl_present_test_invalidate_in_copy(unsigned int enabled) { gl_present_test_invalidate_during_copy = enabled; }
void gl_present_test_resize(unsigned int width, unsigned int height)
{
    stats.width = width;
    stats.height = height;
    invalidate_exports();
}
void gl_present_test_invalidate_exports(void) { invalidate_exports(); }
int gl_present_test_copy_target(unsigned int target) { return copy_frame(target, 1); }
int gl_present_test_idle_copy(void) { return copy_idle_target(); }

/* The private handles retained across stock's graphics teardown, alongside
 * the new stock context. The real stock registry lookup runs in the test. */
void gl_present_test_context_lifetime(unsigned int revoked)
{
    struct egl_binding_display *display = egl_find_native_display(egl_get_runtime(), 1);
    *display = (struct egl_binding_display){0};
    display->configuration.initialized = 1;
    test_context_node = (struct egl_registry_node){
        .object = (void *)(revoked ? &test_stock_context : &test_private_context)};
    test_surface_node = (struct egl_registry_node){.object = (void *)&test_private_surface};
    display->contexts = (struct egl_registry){1, &test_context_node};
    display->surfaces = (struct egl_registry){revoked ? 0u : 1u, revoked ? 0 : &test_surface_node};
    gl.display = 1;
    gl.context = &test_private_context;
    gl.pixmap_surfaces[2] = &test_private_surface;
    gl.thread = revoked ? (void *)0x55555550u : 0;
    gl.command_buffer = revoked ? (void *)0x55555550u : 0;
    gl.view_started = 1;
    session_state = FM_GL_CLOSING;
}
int gl_present_test_release_private(void) { return release_private(); }
unsigned int gl_present_test_private_live(void) { return private_live(); }
void gl_present_test_finish_close(void) { released = failed = 1; close_poll(); }
int gl_present_test_state(void) { return FM_GLDisplay_state(&test_display); }
int gl_present_test_released(void) { return FM_GLDisplay_released(&test_display); }
void gl_present_test_close(void) { FM_GLDisplay_close(&test_display); }

static const void * const test_api[] = {
    gl_present_test_initialize, gl_present_test_egl_boundary,
    gl_present_test_resize, gl_present_test_invalidate_exports, gl_present_test_copy_target,
    gl_present_test_idle_copy,
    gl_present_test_invalidate_in_copy,
    gl_present_test_copy, gl_present_test_free_target, gl_present_test_flip,
    gl_present_test_output, gl_present_test_continuous,
    gl_present_test_premultiplied, gl_present_test_retained, gl_present_test_damage,
    gl_present_test_set_copy_result, gl_present_test_hide_in_copy, x70_compositor_scanout_uses,
    gl_present_test_context_lifetime, gl_present_test_release_private, gl_present_test_private_live,
    gl_present_test_finish_close, gl_present_test_close, gl_present_test_released,
    gl_present_test_state, gl_present_test_hidden_asset_requests, gl_present_test_requests,
    gl_present_test_time, gl_present_test_opaque, gl_present_test_follow_up,
    gl_present_test_follow_up_due, gl_present_test_follow_up_draw
};
__attribute__((section(".text.x70mod_runtime")))
unsigned int gl_present_test_api(unsigned int index)
{
    return index < sizeof(test_api) / sizeof(test_api[0]) ?
        (unsigned int)test_api[index] : 0;
}
