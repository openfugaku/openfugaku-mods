/* The kept GLES session (fm_gpu_session.h): the state machine over a body's
 * EGL (fm_gpu_session_port.h). Portable; the host check runs it over a fake EGL.
 *
 * Everything that touches EGL runs under stock's display lock: frames inside
 * stock's composition (the provider calls FM_GpuSession_painting and
 * FM_GpuSession_painted there), the close and a change of picture on the
 * caller's task with the lock taken here. The EGL binding on these bodies is
 * one for the whole camera, not one per task, so whoever holds the lock may
 * bind. Every path leaves stock's API bound and stock's context current. */
#include "fm_gpu_session.h"
#include "fm_gpu_session_port.h"

enum {
    EGL_SUCCESS = 0x3000,
    EGL_CONFIG_ID = 0x3028,
    EGL_NONE = 0x3038,
    EGL_HEIGHT = 0x3056,
    EGL_WIDTH = 0x3057,
    EGL_DRAW = 0x3059,
    EGL_READ = 0x305a,
    EGL_OPENVG_IMAGE = 0x3096,
    EGL_OPENGL_ES_API = 0x30a0,
    /* Outputs of different sizes a session draws onto (a rear screen, a
     * viewfinder, an external display). */
    OUTPUT_SURFACES = 4,
    STACK_FILL = 0xa5,
};

struct output_surface {
    void *surface;
    uint32_t width, height;
    /* The output's color memory the surface draws into (0: not told). */
    uintptr_t memory;
    /* stats.frames when it was last drawn into. */
    uint32_t used;
};

static struct {
    const struct FM_GpuClient *client;
    uint32_t route;
    /* Route IMAGE: the picture wanted, and the one image_surface is of. */
    void *picture, *surface_picture;
    void *config, *context;
    void *image_surface;
    uint32_t image_width, image_height;
    struct output_surface outputs[OUTPUT_SURFACES];
    /* The surface the context was last current on. */
    void *last_surface;
    uint32_t client_open;
    /* Route IMAGE: the target does not hold the client's last frame. */
    uint32_t fresh;
    uint32_t saved_api;
    void *saved_context, *saved_draw, *saved_read;
    /* stats.memory_min holds a frame of this session. */
    uint32_t memory_seen;
    /* The counter before stock painted the output being composed, and at
     * the end of the session's last frame (0: none yet). */
    uint64_t painting_tick, frame_end_tick;
} s;

static struct FM_GpuSessionStats stats;
static volatile uint32_t dirty;
static uint32_t last_egl, last_gl;

struct call {
    uint32_t route;
    void *stock_surface;
    uint32_t width, height;
    uintptr_t memory;
};

/* The error of the EGL call just made; 1 when it succeeded. */
static int egl_ok(void)
{
    ++stats.egl_calls;
    last_egl = FM_GpuSessionPort_eglError();
    return last_egl == EGL_SUCCESS;
}

static void close_egl(void)
{
    if (!egl_ok())
        ++stats.close_errors;
}

/* Destroy everything the session made. The lock is held. saved: s.saved_api
 * is stock's API of this composition; otherwise it is asked for. Leaves
 * stock's API bound. */
static void teardown(int saved)
{
    void *display = FM_GpuSessionPort_display();
    uint32_t api = s.saved_api;
    unsigned int i;
    int had = s.context != 0;

    if (!saved) {
        api = FM_GpuSessionPort_queryApi();
        close_egl();
    }
    FM_GpuSessionPort_bindApi(EGL_OPENGL_ES_API);
    close_egl();
    if (s.client_open) {
        int current = 0;
        if (s.context && s.last_surface) {
            current = FM_GpuSessionPort_makeCurrent(display, s.last_surface, s.last_surface,
                                                    s.context) != 0;
            if (!egl_ok())
                current = 0;
        }
        s.client->close(s.client->self, current);
        s.client_open = 0;
    }
    if (s.context) {
        FM_GpuSessionPort_makeCurrent(display, 0, 0, 0);
        close_egl();
    }
    if (s.image_surface) {
        FM_GpuSessionPort_destroySurface(display, s.image_surface);
        close_egl();
    }
    for (i = 0; i < OUTPUT_SURFACES; ++i) {
        if (s.outputs[i].surface) {
            FM_GpuSessionPort_destroySurface(display, s.outputs[i].surface);
            close_egl();
        }
        s.outputs[i].surface = 0;
    }
    if (s.context) {
        FM_GpuSessionPort_destroyContext(display, s.context);
        close_egl();
    }
    FM_GpuSessionPort_bindApi(api);
    close_egl();
    s.context = s.config = s.image_surface = s.last_surface = s.surface_picture = 0;
    if (had)
        ++stats.closed;
    if (!FM_GpuSessionPort_memory(&stats.memory_closed))
        stats.memory_closed = (struct FM_GpuDriverMemory){0, 0, 0};
}

/* A call failed: nothing of the session stays, and the session is
 * unavailable until the client closes it. */
static void fail(int saved)
{
    stats.failed_step = stats.step;
    stats.failed_egl = last_egl;
    stats.failed_gl = last_gl;
    stats.failed_frame = stats.frames;
    teardown(saved);
    ++stats.refused;
    stats.state = FM_GPU_SESSION_UNAVAILABLE;
    stats.step = FM_GPU_STEP_NONE;
    if (s.client && s.client->ended)
        s.client->ended(s.client->self);
}

static int save_binding(void)
{
    stats.step = FM_GPU_STEP_SAVE;
    s.saved_api = FM_GpuSessionPort_queryApi();
    if (!egl_ok()) return 0;
    s.saved_context = FM_GpuSessionPort_currentContext();
    if (!egl_ok()) return 0;
    s.saved_draw = FM_GpuSessionPort_currentSurface(EGL_DRAW);
    if (!egl_ok()) return 0;
    s.saved_read = FM_GpuSessionPort_currentSurface(EGL_READ);
    return egl_ok();
}

static int binding_restored(void)
{
    void *context, *draw, *read;
    uint32_t api;
    stats.step = FM_GPU_STEP_BINDING;
    api = FM_GpuSessionPort_queryApi();
    if (!egl_ok()) return 0;
    context = FM_GpuSessionPort_currentContext();
    if (!egl_ok()) return 0;
    draw = FM_GpuSessionPort_currentSurface(EGL_DRAW);
    if (!egl_ok()) return 0;
    read = FM_GpuSessionPort_currentSurface(EGL_READ);
    if (!egl_ok()) return 0;
    if (api == s.saved_api && context == s.saved_context && draw == s.saved_draw &&
        read == s.saved_read) {
        ++stats.binding_match;
        return 1;
    }
    ++stats.binding_miss;
    return 0;
}

/* The config of stock's surface, through its id: the session's context and
 * surfaces use the config stock composes with. */
static int choose_config(void *display, void *stock_surface)
{
    int32_t attributes[3] = {EGL_CONFIG_ID, 0, EGL_NONE}, count = 0;
    stats.step = FM_GPU_STEP_CONFIG;
    FM_GpuSessionPort_querySurface(display, stock_surface, EGL_CONFIG_ID, &attributes[1]);
    if (!egl_ok()) return 0;
    FM_GpuSessionPort_chooseConfig(display, attributes, &s.config, 1, &count);
    if (!egl_ok()) return 0;
    return count > 0 && s.config;
}

/* Route IMAGE: the pbuffer of the wanted picture's image. Stock's API is
 * bound and stock's context current: the image is that context's. */
static void *image_target(void *display)
{
    static const int32_t none[] = {EGL_NONE};
    int32_t value = 0;
    stats.step = FM_GPU_STEP_IMAGE_SURFACE;
    if (s.image_surface && s.surface_picture != s.picture) {
        FM_GpuSessionPort_bindApi(EGL_OPENGL_ES_API);
        if (!egl_ok()) return 0;
        FM_GpuSessionPort_destroySurface(display, s.image_surface);
        if (s.last_surface == s.image_surface) s.last_surface = 0;
        s.image_surface = 0;
        if (!egl_ok()) return 0;
        FM_GpuSessionPort_bindApi(s.saved_api);
        if (!egl_ok()) return 0;
    }
    if (!s.image_surface) {
        s.image_surface = FM_GpuSessionPort_createPbufferFromClientBuffer(
            display, EGL_OPENVG_IMAGE, FM_GpuSessionPort_pictureImage(s.picture), s.config, none);
        if (!egl_ok() || !s.image_surface) return 0;
        ++stats.surfaces;
        s.surface_picture = s.picture;
        s.fresh = 1;
        FM_GpuSessionPort_querySurface(display, s.image_surface, EGL_WIDTH, &value);
        if (!egl_ok()) return 0;
        s.image_width = (uint32_t)value;
        FM_GpuSessionPort_querySurface(display, s.image_surface, EGL_HEIGHT, &value);
        if (!egl_ok()) return 0;
        s.image_height = (uint32_t)value;
    }
    return s.image_surface;
}

/* Destroy one of the session's surfaces. Stock's API is bound on entry and
 * on return. 1 when every call succeeded. */
static int destroy_surface(void *display, void *surface)
{
    FM_GpuSessionPort_bindApi(EGL_OPENGL_ES_API);
    if (!egl_ok()) return 0;
    FM_GpuSessionPort_destroySurface(display, surface);
    if (s.last_surface == surface) s.last_surface = 0;
    if (!egl_ok()) return 0;
    FM_GpuSessionPort_bindApi(s.saved_api);
    return egl_ok();
}

/* Route OUTPUT: a pbuffer of the output's size. On these drivers such a
 * surface has no color memory of its own: when it is first made current it
 * takes the address the driver holds then (FM_GpuSessionPort_aliasMemory),
 * for good. That address is the output stock created last, so the surface
 * is the output only when the two are equal: a surface is kept per size and
 * memory, a new one is made only while the driver's address is this
 * output's, and otherwise the session ends (stock composes two outputs
 * with one address; the client draws another way). */
static void *output_target(void *display, uint32_t width, uint32_t height, uintptr_t memory)
{
    int32_t attributes[5] = {EGL_WIDTH, (int32_t)width, EGL_HEIGHT, (int32_t)height, EGL_NONE};
    unsigned int i, slot = OUTPUT_SURFACES, oldest = 0;
    uintptr_t alias;
    stats.step = FM_GPU_STEP_OUTPUT_SURFACE;
    for (i = 0; i < OUTPUT_SURFACES; ++i) {
        struct output_surface *o = &s.outputs[i];
        if (o->surface && o->width == width && o->height == height && o->memory == memory) {
            o->used = stats.frames;
            return o->surface;
        }
        if (!o->surface && slot == OUTPUT_SURFACES)
            slot = i;
        if (o->surface && o->used < s.outputs[oldest].used)
            oldest = i;
    }
    if (!width || !height)
        return 0;
    alias = FM_GpuSessionPort_aliasMemory();
    if (memory && alias && alias != memory) {
        stats.step = FM_GPU_STEP_ALIAS;
        ++stats.alias_refused;
        return 0;
    }
    if (slot == OUTPUT_SURFACES) {
        /* Every slot holds another output: the one unused longest goes. */
        slot = oldest;
        if (!destroy_surface(display, s.outputs[slot].surface))
            return 0;
        s.outputs[slot].surface = 0;
        ++stats.surfaces_dropped;
    }
    s.outputs[slot].surface = FM_GpuSessionPort_createPbuffer(display, s.config, attributes);
    if (!egl_ok() || !s.outputs[slot].surface) {
        s.outputs[slot].surface = 0;
        return 0;
    }
    s.outputs[slot].width = width;
    s.outputs[slot].height = height;
    s.outputs[slot].memory = memory;
    s.outputs[slot].used = stats.frames;
    ++stats.surfaces;
    return s.outputs[slot].surface;
}

static void count_frame(uint32_t index, uint32_t route, uint32_t width, uint32_t height)
{
    const uint32_t pages = FM_GpuSessionPort_pages();
    const uint32_t now = FM_GpuSessionPort_milliseconds();
    if (!stats.frames) {
        stats.pages_first = stats.pages_min = stats.pages_max = pages;
        stats.first_ms = now;
    }
    if (pages < stats.pages_min) stats.pages_min = pages;
    if (pages > stats.pages_max) stats.pages_max = pages;
    stats.pages_last = pages;
    stats.last_ms = now;
    stats.width = width;
    stats.height = height;
    stats.end[index % FM_GPU_SESSION_TICKS] = FM_GpuSessionPort_ticks();
    if (FM_GpuSessionPort_memory(&stats.memory_frame)) {
        const struct FM_GpuDriverMemory *now = &stats.memory_frame;
        struct FM_GpuDriverMemory *least = &stats.memory_min;
        if (!s.memory_seen) *least = *now;
        if (now->pool_free < least->pool_free) least->pool_free = now->pool_free;
        if (now->pool_largest < least->pool_largest) least->pool_largest = now->pool_largest;
        if (now->heap_free < least->heap_free) least->heap_free = now->heap_free;
        s.memory_seen = 1;
    }
    ++stats.frames;
    if (route == FM_GPU_ROUTE_IMAGE) ++stats.frames_image;
    else ++stats.frames_output;
}

/* The lock is held and the session is open: it rests from here. */
static void rest(void)
{
    stats.state = FM_GPU_SESSION_RESTING;
    s.painting_tick = s.frame_end_tick = 0;
    ++stats.rests;
}

/* One frame, on the lent stack. */
static void frame(void *context)
{
    const struct call *call = context;
    const struct FM_GpuClient *client = s.client;
    const uint32_t index = stats.frames;
    void *display = FM_GpuSessionPort_display();
    void *target;
    struct FM_GpuFrame info;
    int drawn;

    last_egl = EGL_SUCCESS;
    last_gl = 0;
    stats.begin[index % FM_GPU_SESSION_TICKS] = FM_GpuSessionPort_ticks();
    stats.painting[index % FM_GPU_SESSION_TICKS] = call->route == FM_GPU_ROUTE_OUTPUT ? s.painting_tick : 0;
    if (call->route == FM_GPU_ROUTE_OUTPUT && s.painting_tick) {
        stats.paint_ticks += stats.begin[index % FM_GPU_SESSION_TICKS] - s.painting_tick;
        ++stats.paint_count;
        s.painting_tick = 0;
    }
    if (!save_binding()) {
        /* Nothing was changed, and stock's API is not known. */
        fail(0);
        return;
    }
    if (client->pool_floor) {
        /* Stock's pictures come from the same pool: below the floor the
         * session gives its memory back before stock runs short. */
        struct FM_GpuDriverMemory memory;
        if (FM_GpuSessionPort_memory(&memory) && memory.pool_largest < client->pool_floor) {
            stats.step = FM_GPU_STEP_MEMORY;
            last_egl = 0;
            goto failed;
        }
    }
    if (!s.config && !choose_config(display, call->stock_surface))
        goto failed;
    info.route = call->route;
    info.index = index;
    info.fresh = 0;
    if (call->route == FM_GPU_ROUTE_IMAGE) {
        target = image_target(display);
        info.width = s.image_width;
        info.height = s.image_height;
        info.fresh = s.fresh;
    } else {
        target = output_target(display, call->width, call->height, call->memory);
        info.width = call->width;
        info.height = call->height;
    }
    if (!target)
        goto failed;
    stats.step = FM_GPU_STEP_BIND;
    FM_GpuSessionPort_bindApi(EGL_OPENGL_ES_API);
    if (!egl_ok())
        goto failed;
    if (!s.context) {
        stats.step = FM_GPU_STEP_CONTEXT;
        s.context = FM_GpuSessionPort_createContext(display, s.config, 0,
                                                    FM_GpuSessionPort_contextAttributes());
        if (!egl_ok() || !s.context) {
            s.context = 0;
            goto failed;
        }
        ++stats.opened;
        stats.state = FM_GPU_SESSION_OPEN;
    }
    stats.step = FM_GPU_STEP_CURRENT;
    if (!FM_GpuSessionPort_makeCurrent(display, target, target, s.context) || !egl_ok()) {
        if (last_egl == EGL_SUCCESS) (void)egl_ok();
        goto failed;
    }
    s.last_surface = target;
    if (!s.client_open) {
        stats.step = FM_GPU_STEP_CLIENT_OPEN;
        /* From here the client is told of the end, whatever its open did. */
        s.client_open = 1;
        if (client->open(client->self) < 0)
            goto failed;
        last_gl = FM_GpuSessionPort_glError();
        if (last_gl)
            goto failed;
    }
    stats.step = FM_GPU_STEP_CLIENT_DRAW;
    drawn = client->draw(client->self, &info);
    if (drawn < 0)
        goto failed;
    stats.step = FM_GPU_STEP_FINISH;
    FM_GpuSessionPort_glFinish();
    last_gl = FM_GpuSessionPort_glError();
    if (last_gl)
        goto failed;
    s.fresh = 0;
    stats.step = FM_GPU_STEP_RELEASE;
    FM_GpuSessionPort_makeCurrent(display, 0, 0, 0);
    if (!egl_ok())
        goto failed;
    stats.step = FM_GPU_STEP_RESTORE;
    FM_GpuSessionPort_bindApi(s.saved_api);
    if (!egl_ok())
        goto failed;
    if (!binding_restored())
        goto failed;
    count_frame(index, call->route, info.width, info.height);
    s.frame_end_tick = stats.end[index % FM_GPU_SESSION_TICKS];
    stats.step = FM_GPU_STEP_NONE;
    if (drawn == FM_GPU_DRAW_REST)
        rest();
    return;
failed:
    fail(1);
}

static void run(uint32_t route, void *stock_surface, uint32_t width, uint32_t height,
                uintptr_t memory)
{
    struct call call = {route, stock_surface, width, height, memory};
    if (!FM_GpuSessionPort_onStack(s.client->stack, s.client->stack_bytes, frame, &call)) {
        stats.step = FM_GPU_STEP_STACK;
        last_egl = last_gl = 0;
        fail(0);
    }
}

static int live(void)
{
    return stats.state == FM_GPU_SESSION_WAITING || stats.state == FM_GPU_SESSION_OPEN;
}

static int resting(void)
{
    return stats.state == FM_GPU_SESSION_RESTING;
}

static void teardown_unsaved(void *unused);

/* The lock is held and stock's display, context and surfaces exist: what
 * the session made goes now, and the session is unavailable. */
static void end_for_stock(uint32_t step)
{
    if (resting())
        ++stats.rest_ended;
    if ((s.context || s.image_surface || s.client_open) &&
        !FM_GpuSessionPort_onStack(s.client->stack, s.client->stack_bytes, teardown_unsaved, 0))
        teardown(0);
    stats.failed_step = step;
    stats.failed_egl = stats.failed_gl = 0;
    stats.failed_frame = stats.frames;
    ++stats.refused;
    stats.state = FM_GPU_SESSION_UNAVAILABLE;
    stats.step = FM_GPU_STEP_NONE;
    if (s.client && s.client->ended)
        s.client->ended(s.client->self);
}

/* 1 when the camera is being switched off: a live session ends here, on
 * the composing task under the lock, while stock's display is whole, and
 * nothing is drawn into this composition or any later one. */
static int switched_off(void)
{
    if (!FM_GpuSessionPort_stockOff())
        return 0;
    ++stats.off_compositions;
    if (live() || resting()) {
        ++stats.off_ended;
        end_for_stock(FM_GPU_STEP_STOCK_OFF);
    }
    return 1;
}

/* A composition passes a resting session: nothing of the driver is called.
 * Stock's pictures come from the pool the session's objects lie in, so the
 * session gives its memory back when the pool's largest free piece falls
 * below the client's resting floor. */
static void rest_composition(void)
{
    const struct FM_GpuClient *client = s.client;
    const uint32_t floor = client->rest_floor ? client->rest_floor : client->pool_floor;
    struct FM_GpuDriverMemory memory;
    ++stats.rest_compositions;
    if (floor && FM_GpuSessionPort_memory(&memory) && memory.pool_largest < floor)
        end_for_stock(FM_GPU_STEP_MEMORY);
}

void FM_GpuSession_painting(void *surface, uint32_t width, uint32_t height)
{
    ++stats.paintings;
    if (switched_off())
        return;
    if (live() && s.route == FM_GPU_ROUTE_OUTPUT) {
        s.painting_tick = FM_GpuSessionPort_ticks();
        if (s.frame_end_tick) {
            const uint64_t rest = s.painting_tick - s.frame_end_tick;
            stats.rest_ticks += rest;
            if (rest > stats.rest_longest) stats.rest_longest = rest;
            ++stats.rest_count;
        }
    }
    if (!live() || s.route != FM_GPU_ROUTE_IMAGE)
        return;
    if (!s.picture || (!dirty && s.surface_picture == s.picture)) {
        ++stats.skipped;
        return;
    }
    /* Cleared first: an invalidate that comes during the frame asks for the
     * next one. */
    dirty = 0;
    run(FM_GPU_ROUTE_IMAGE, surface, width, height, 0);
}

void FM_GpuSession_painted(void *surface, uint32_t width, uint32_t height, uintptr_t memory)
{
    ++stats.painteds;
    if (FM_GpuSessionPort_stockOff()) {
        /* The sign came inside this composition. */
        if (live() || resting()) {
            ++stats.off_ended;
            end_for_stock(FM_GPU_STEP_STOCK_OFF);
        }
        return;
    }
    if (resting()) {
        rest_composition();
        return;
    }
    if (!live() || s.route != FM_GPU_ROUTE_OUTPUT)
        return;
    run(FM_GPU_ROUTE_OUTPUT, surface, width, height, memory);
}

void FM_GpuSession_stockEnding(void)
{
    ++stats.stock_ends;
    if (!live() && !resting())
        return;
    /* Stock's lock is held by whoever asked stock to end, and stock's
     * display, context and surfaces are still there: ours go first. A
     * session is normally gone by now (switched_off); this is for a body
     * that gives no earlier sign, and for an end without one. */
    end_for_stock(FM_GPU_STEP_STOCK_END);
}

int FM_GpuSession_stockOff(void)
{
    return FM_GpuSessionPort_stockOff() != 0;
}

int FM_GpuSession_open(uint32_t route, const struct FM_GpuClient *client, void *picture)
{
    struct FM_GpuDriverMemory memory;
    unsigned int i;
    ++stats.opens;
    if (stats.state != FM_GPU_SESSION_CLOSED || !FM_GpuSessionPort_available() ||
        !FM_GpuSessionPort_display())
        return -1;
    if (FM_GpuSessionPort_stockOff()) {
        /* Nothing opens while the camera switches off. */
        ++stats.off_refused;
        stats.failed_step = FM_GPU_STEP_STOCK_OFF;
        stats.failed_egl = stats.failed_gl = 0;
        stats.failed_frame = stats.frames;
        return -1;
    }
    if ((route != FM_GPU_ROUTE_IMAGE && route != FM_GPU_ROUTE_OUTPUT) || !client ||
        !client->open || !client->draw || !client->close || !client->stack ||
        ((uintptr_t)client->stack & 15u) || client->stack_bytes < 4096u)
        return -1;
    if (FM_GpuSessionPort_memory(&memory)) {
        stats.memory_open = memory;
        if (memory.pool_largest < client->pool_bytes || memory.heap_free < client->heap_bytes) {
            ++stats.memory_refused;
            stats.failed_step = FM_GPU_STEP_MEMORY;
            stats.failed_egl = stats.failed_gl = 0;
            stats.failed_frame = stats.frames;
            return -1;
        }
    } else {
        stats.memory_open = (struct FM_GpuDriverMemory){0, 0, 0};
    }
    for (i = 0; i < client->stack_bytes; ++i)
        ((unsigned char *)client->stack)[i] = STACK_FILL;
    FM_GpuSessionPort_lock();
    s.client = client;
    s.route = route;
    s.picture = route == FM_GPU_ROUTE_IMAGE ? picture : 0;
    s.client_open = 0;
    s.fresh = 0;
    s.memory_seen = 0;
    s.painting_tick = s.frame_end_tick = 0;
    stats.paint_count = stats.rest_count = 0;
    stats.paint_ticks = stats.rest_ticks = stats.rest_longest = 0;
    dirty = 1;
    stats.route = route;
    stats.failed_step = stats.failed_egl = stats.failed_gl = stats.failed_frame = 0;
    stats.tick_hz = FM_GpuSessionPort_tickHz();
    stats.state = FM_GPU_SESSION_WAITING;
    FM_GpuSessionPort_unlock();
    return 0;
}

void FM_GpuSession_invalidate(void)
{
    dirty = 1;
}

static void teardown_unsaved(void *unused)
{
    (void)unused;
    teardown(0);
}

/* Route IMAGE's surface off the old picture. */
static void drop_image_surface(void *unused)
{
    void *display = FM_GpuSessionPort_display();
    const uint32_t api = FM_GpuSessionPort_queryApi();
    (void)unused;
    close_egl();
    FM_GpuSessionPort_bindApi(EGL_OPENGL_ES_API);
    close_egl();
    FM_GpuSessionPort_destroySurface(display, s.image_surface);
    close_egl();
    FM_GpuSessionPort_bindApi(api);
    close_egl();
    if (s.last_surface == s.image_surface) s.last_surface = 0;
    s.image_surface = s.surface_picture = 0;
}

void FM_GpuSession_setPicture(void *picture)
{
    if (!live() || s.route != FM_GPU_ROUTE_IMAGE)
        return;
    FM_GpuSessionPort_lock();
    if (live()) {
        if (s.image_surface && s.surface_picture != picture &&
            !FM_GpuSessionPort_onStack(s.client->stack, s.client->stack_bytes, drop_image_surface, 0))
            drop_image_surface(0);
        s.picture = picture;
        dirty = 1;
    }
    FM_GpuSessionPort_unlock();
}

void FM_GpuSession_close(void)
{
    if (stats.state == FM_GPU_SESSION_CLOSED)
        return;
    FM_GpuSessionPort_lock();
    if (s.context || s.image_surface || s.client_open) {
        if (!FM_GpuSessionPort_onStack(s.client->stack, s.client->stack_bytes, teardown_unsaved, 0))
            teardown(0);
    }
    s.client = 0;
    s.picture = 0;
    stats.state = FM_GPU_SESSION_CLOSED;
    FM_GpuSessionPort_unlock();
}

int FM_GpuSession_rest(void)
{
    int result = -1;
    if (stats.state != FM_GPU_SESSION_OPEN)
        return -1;
    FM_GpuSessionPort_lock();
    if (stats.state == FM_GPU_SESSION_OPEN) {
        rest();
        result = 0;
    }
    FM_GpuSessionPort_unlock();
    return result;
}

int FM_GpuSession_resume(void)
{
    int result = -1;
    if (!resting())
        return -1;
    FM_GpuSessionPort_lock();
    if (resting()) {
        stats.state = FM_GPU_SESSION_OPEN;
        ++stats.resumes;
        result = 0;
    }
    FM_GpuSessionPort_unlock();
    return result;
}

void FM_GpuSession_lock(void)
{
    FM_GpuSessionPort_lock();
}

void FM_GpuSession_unlock(void)
{
    FM_GpuSessionPort_unlock();
}

enum FM_GpuSessionState FM_GpuSession_state(void)
{
    return (enum FM_GpuSessionState)stats.state;
}

const struct FM_GpuSessionStats *FM_GpuSession_stats(void)
{
    return &stats;
}

uint32_t FM_GpuSession_milliseconds(void) { return FM_GpuSessionPort_milliseconds(); }

int FM_GpuSession_memory(struct FM_GpuDriverMemory *out)
{
    struct FM_GpuDriverMemory memory;
    if (!out || !FM_GpuSessionPort_memory(&memory))
        return 0;
    *out = memory;
    return 1;
}

uint32_t FM_GpuSession_stackUsed(void)
{
    const struct FM_GpuClient *client = s.client;
    uint32_t i;
    if (!client)
        return 0;
    for (i = 0; i < client->stack_bytes && ((const unsigned char *)client->stack)[i] == STACK_FILL; ++i) {}
    return client->stack_bytes - i;
}

const char *FM_GpuSession_stepName(uint32_t step)
{
    static const char *const names[FM_GPU_STEP_COUNT] = {
        "-", "NAMES", "STACK", "SAVE BINDING", "CONFIG", "IMAGE SURFACE", "OUTPUT SURFACE",
        "BIND API", "CREATE CONTEXT", "MAKE CURRENT", "CLIENT OPEN", "CLIENT DRAW", "FINISH",
        "RELEASE", "RESTORE API", "BINDING DIFFERS", "DESTROY", "OUTPUT MEMORY", "STOCK ENDED",
        "DRIVER MEMORY", "SWITCHED OFF",
    };
    return step < FM_GPU_STEP_COUNT ? names[step] : "?";
}
