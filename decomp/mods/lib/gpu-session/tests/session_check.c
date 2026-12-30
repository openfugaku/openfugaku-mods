/* The kept GLES session (fm_gpu_session.h) over a fake EGL that keeps the
 * one binding per API these drivers have, counts live objects and fails a
 * chosen call: a session is opened once and kept over stock's compositions,
 * stock's binding is back after every frame, route IMAGE draws only when
 * asked, an output of another size gets its own surface, and every failed
 * call, at every position, leaves nothing in the driver, stock's binding
 * as it was, and the session unavailable without a second try. */
#include "fm_gpu_session.h"
#include "fm_gpu_session_port.h"
#include "utest.h"
#include <string.h>

enum { VG = 0x30a1, GLES = 0x30a0, OK = 0x3000, BAD_ACCESS = 0x3002, BAD_ALLOC = 0x3003 };

static struct {
    int available;
    uint32_t api, error;
    /* Per API: the current context and surface. */
    void *vg_context, *vg_surface, *gles_context, *gles_surface;
    int contexts, surfaces, image_surfaces;
    /* Fail the EGL call with this number (counted from 1 since the last
     * reset of calls); 0 never. */
    unsigned int calls, fail_at;
    int lock, locks, unlocks, stock_composes;
    int refuse_stack, stacks;
    int break_binding;
    uint32_t gl_error, finishes;
    uint64_t ticks;
    uint32_t pages;
    void *last_image;
    /* Stock ended its display. */
    int ended;
    /* Stock's first sign that the camera is being switched off; the times
     * the session asked. */
    int off, off_asked;
    /* The address a new plain surface takes, and the driver's memory (told
     * when `memory_told`). */
    uintptr_t alias;
    int memory_told;
    struct FM_GpuDriverMemory memory;
} egl;

static int stock_context_object, stock_surface_object, other_surface_object;
#define STOCK_CONTEXT ((void *)&stock_context_object)
#define STOCK_SURFACE ((void *)&stock_surface_object)
enum { REAR_MEMORY = 0x9b54000, FINDER_MEMORY = 0x9b55000, HDMI_MEMORY = 0x6c389000 };

static struct {
    int opens, draws, closes, closes_current, open_result, draw_result, ended, ended_unlocked;
    struct FM_GpuFrame last;
    int drew_with_context, drew_under_lock, drew_on_stack;
    /* The memory of the surface the last frame was drawn into. */
    uintptr_t drew_into;
} client;
static unsigned char stack[8192] __attribute__((aligned(16)));
static int on_lent_stack;

static void reset(void)
{
    memset(&egl, 0, sizeof egl);
    memset(&client, 0, sizeof client);
    egl.available = 1;
    egl.api = VG;
    egl.error = OK;
    egl.vg_context = STOCK_CONTEXT;
    egl.vg_surface = STOCK_SURFACE;
    egl.pages = 43;
    egl.alias = REAR_MEMORY;
}

/* 1 when the call may proceed. */
static int call(void)
{
    egl.error = OK;
    if (++egl.calls == egl.fail_at) {
        egl.error = BAD_ALLOC;
        return 0;
    }
    return 1;
}

int FM_GpuSessionPort_available(void) { return egl.available; }
int FM_GpuSessionPort_stockOff(void) { ++egl.off_asked; return egl.off; }
void *FM_GpuSessionPort_display(void) { return egl.ended ? (void *)0 : (void *)1; }
uint32_t FM_GpuSessionPort_eglError(void) { return egl.error; }
uint32_t FM_GpuSessionPort_queryApi(void) { return call() ? egl.api : 0; }
uint32_t FM_GpuSessionPort_bindApi(uint32_t api)
{
    if (!call()) return 0;
    /* A driver that loses stock's context when the API comes back. */
    if (egl.break_binding && api == VG && egl.api == GLES)
        egl.vg_context = (void *)&other_surface_object;
    egl.api = api;
    return 1;
}
void *FM_GpuSessionPort_currentContext(void)
{
    if (!call()) return 0;
    return egl.api == VG ? egl.vg_context : egl.gles_context;
}
void *FM_GpuSessionPort_currentSurface(int32_t which)
{
    (void)which;
    if (!call()) return 0;
    return egl.api == VG ? egl.vg_surface : egl.gles_surface;
}
void *FM_GpuSessionPort_currentDisplay(void) { return (void *)1; }
uint32_t FM_GpuSessionPort_chooseConfig(void *display, const int32_t *attributes, void **config,
                                        int32_t size, int32_t *count)
{
    (void)display; (void)size;
    if (!call()) return 0;
    *config = (void *)(uintptr_t)(0x1000 + attributes[1]);
    *count = 1;
    return 1;
}
struct surface { uint32_t width, height; int image; uintptr_t memory; };
uint32_t FM_GpuSessionPort_querySurface(void *display, void *surface, int32_t attribute, int32_t *value)
{
    (void)display;
    if (!call()) return 0;
    if (attribute == 0x3028) *value = 6;
    else if (surface == STOCK_SURFACE) *value = attribute == 0x3057 ? 720 : 480;
    else *value = (int32_t)(attribute == 0x3057 ? ((struct surface *)surface)->width
                                                : ((struct surface *)surface)->height);
    return 1;
}
void *FM_GpuSessionPort_createContext(void *display, void *config, void *share, const int32_t *attributes)
{
    static int context;
    (void)display; (void)share; (void)attributes;
    if (!call()) return 0;
    if (egl.api != GLES || config != (void *)(uintptr_t)0x1006) { egl.error = BAD_ACCESS; return 0; }
    ++egl.contexts;
    return &context;
}
uint32_t FM_GpuSessionPort_destroyContext(void *display, void *context)
{
    (void)display;
    if (!call()) return 0;
    if (!context || egl.gles_context == context) { egl.error = BAD_ACCESS; return 0; }
    --egl.contexts;
    return 1;
}
static struct surface pool[16];
static void *new_surface(uint32_t width, uint32_t height, int image)
{
    unsigned int i;
    for (i = 0; i < 16 && pool[i].width; ++i) {}
    if (i == 16) return 0;
    pool[i] = (struct surface){width, height, image, 0};
    ++egl.surfaces;
    egl.image_surfaces += image;
    return &pool[i];
}
void *FM_GpuSessionPort_createPbuffer(void *display, void *config, const int32_t *attributes)
{
    (void)display; (void)config;
    if (!call()) return 0;
    return new_surface((uint32_t)attributes[1], (uint32_t)attributes[3], 0);
}
void *FM_GpuSessionPort_createPbufferFromClientBuffer(void *display, uint32_t type, void *buffer,
                                                      void *config, const int32_t *attributes)
{
    (void)display; (void)config; (void)attributes;
    if (!call()) return 0;
    /* The image belongs to stock's OpenVG context, which must be the bound
     * API's current one. */
    if (type != 0x3096 || egl.api != VG || !buffer) { egl.error = BAD_ACCESS; return 0; }
    egl.last_image = buffer;
    return new_surface(320, 96, 1);
}
uint32_t FM_GpuSessionPort_destroySurface(void *display, void *surface)
{
    struct surface *item = surface;
    (void)display;
    if (!call()) return 0;
    if (!item || !item->width || egl.gles_surface == surface) { egl.error = BAD_ACCESS; return 0; }
    egl.image_surfaces -= item->image;
    item->width = 0;
    --egl.surfaces;
    return 1;
}
uint32_t FM_GpuSessionPort_makeCurrent(void *display, void *draw, void *read, void *context)
{
    (void)display; (void)read;
    if (!call()) return 0;
    if (egl.api != GLES || draw == egl.vg_surface) { egl.error = BAD_ACCESS; return 0; }
    egl.gles_context = context;
    egl.gles_surface = draw;
    /* A plain surface takes the driver's address at its first make-current. */
    if (draw && !((struct surface *)draw)->image && !((struct surface *)draw)->memory)
        ((struct surface *)draw)->memory = egl.alias;
    return 1;
}
uint32_t FM_GpuSessionPort_glError(void)
{
    const uint32_t error = egl.gl_error;
    egl.gl_error = 0;
    return error;
}
void FM_GpuSessionPort_glFinish(void) { ++egl.finishes; }
const int32_t *FM_GpuSessionPort_contextAttributes(void)
{
    static const int32_t attributes[] = {0x3098, 1, 0x3038};
    return attributes;
}
void *FM_GpuSessionPort_pictureImage(void *picture) { return picture; }
void FM_GpuSessionPort_lock(void)
{
    /* Not recursive, and never taken inside stock's composition. */
    if (egl.lock) ++egl.stock_composes;
    egl.lock = 1;
    ++egl.locks;
}
void FM_GpuSessionPort_unlock(void) { egl.lock = 0; ++egl.unlocks; }
int FM_GpuSessionPort_onStack(void *base, uint32_t bytes, void (*function)(void *), void *context)
{
    if (egl.refuse_stack || base != stack || bytes != sizeof stack) return 0;
    ++egl.stacks;
    on_lent_stack = 1;
    function(context);
    on_lent_stack = 0;
    return 1;
}
uint64_t FM_GpuSessionPort_ticks(void) { return egl.ticks += 10; }
uint32_t FM_GpuSessionPort_tickHz(void) { return 1000; }
uint32_t FM_GpuSessionPort_milliseconds(void) { return (uint32_t)egl.ticks; }
uint32_t FM_GpuSessionPort_pages(void) { return egl.pages; }
uintptr_t FM_GpuSessionPort_aliasMemory(void) { return egl.alias; }
int FM_GpuSessionPort_memory(struct FM_GpuDriverMemory *out)
{
    if (!egl.memory_told) return 0;
    *out = egl.memory;
    return 1;
}

static int client_open(void *self)
{
    (void)self;
    ++client.opens;
    return client.open_result;
}
static int client_draw(void *self, const struct FM_GpuFrame *frame)
{
    (void)self;
    ++client.draws;
    client.last = *frame;
    client.drew_with_context += egl.api == GLES && egl.gles_context && egl.gles_surface;
    client.drew_under_lock += egl.lock;
    client.drew_on_stack += on_lent_stack;
    client.drew_into = egl.gles_surface ? ((struct surface *)egl.gles_surface)->memory : 0;
    return client.draw_result;
}
static void client_close(void *self, int current)
{
    (void)self;
    ++client.closes;
    client.closes_current += current && egl.api == GLES && egl.gles_context;
}
static void client_ended(void *self)
{
    (void)self;
    ++client.ended;
    client.ended_unlocked += !egl.lock;
}
static const struct FM_GpuClient the_client = {
    .open = client_open, .draw = client_draw, .close = client_close, .ended = client_ended,
    .stack = stack, .stack_bytes = sizeof stack,
};

/* One of stock's compositions of one output whose color memory is at
 * `memory`. */
static void compose_at(uint32_t width, uint32_t height, uintptr_t memory)
{
    egl.lock = 1;
    FM_GpuSession_painting(STOCK_SURFACE, width, height);
    FM_GpuSession_painted(STOCK_SURFACE, width, height, memory);
    egl.lock = 0;
}

/* The same, of the output stock created last. */
static void compose(uint32_t width, uint32_t height)
{
    compose_at(width, height, egl.alias);
}

/* Stock changes to another output: it creates that output's surface, which
 * sets the driver's address, and destroys the old one. */
static void stock_output(uintptr_t memory)
{
    egl.alias = memory;
}

/* Stock's binding is as stock left it and nothing of ours is current. */
static int stock_binding(void)
{
    return egl.api == VG && egl.vg_context == STOCK_CONTEXT && egl.vg_surface == STOCK_SURFACE &&
           !egl.gles_context && !egl.gles_surface;
}

UTEST(session, refuses_without_a_provider_and_bad_clients)
{
    struct FM_GpuClient bad = the_client;
    reset();
    egl.available = 0;
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), -1);
    egl.available = 1;
    ASSERT_EQ(FM_GpuSession_open(0, &the_client, 0), -1);
    bad.stack = stack + 8;
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &bad, 0), -1);
    bad = the_client;
    bad.draw = 0;
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &bad, 0), -1);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
    ASSERT_EQ(egl.calls, 0u);
}

UTEST(session, output_route_keeps_one_context_over_300_compositions)
{
    const uint32_t frames = FM_GpuSession_stats()->frames, match = FM_GpuSession_stats()->binding_match;
    unsigned int i;
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_WAITING);
    ASSERT_EQ(egl.calls, 0u);
    /* A second open is refused and changes nothing. */
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_IMAGE, &the_client, 0), -1);
    for (i = 0; i < 300; ++i) {
        compose(720, 480);
        ASSERT_TRUE(stock_binding());
        ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_OPEN);
    }
    ASSERT_EQ(client.opens, 1);
    ASSERT_EQ(client.draws, 300);
    ASSERT_EQ(client.drew_with_context, 300);
    ASSERT_EQ(client.drew_under_lock, 300);
    ASSERT_EQ(client.drew_on_stack, 300);
    ASSERT_EQ(egl.finishes, 300u);
    ASSERT_EQ(egl.contexts, 1);
    ASSERT_EQ(egl.surfaces, 1);
    ASSERT_EQ(client.last.route, (uint32_t)FM_GPU_ROUTE_OUTPUT);
    ASSERT_EQ(client.last.width, 720u);
    ASSERT_EQ(client.last.height, 480u);
    ASSERT_EQ(FM_GpuSession_stats()->frames - frames, 300u);
    ASSERT_EQ(FM_GpuSession_stats()->binding_match - match, 300u);
    ASSERT_EQ(FM_GpuSession_stats()->pages_min, 43u);
    ASSERT_EQ(FM_GpuSession_stats()->pages_max, 43u);
    /* Where the time went: stock's painting before each frame, and the
     * rest between a frame's end and the next painting (the fake's counter
     * steps by ten). */
    {
        struct FM_GpuDriverMemory now = {1, 2, 3};
        ASSERT_EQ(FM_GpuSession_memory(0), 0);
        ASSERT_EQ(FM_GpuSession_memory(&now), egl.memory_told ? 1 : 0);
    }
    ASSERT_EQ(FM_GpuSession_stats()->paint_count, 300u);
    ASSERT_EQ(FM_GpuSession_stats()->rest_count, 299u);
    ASSERT_TRUE(FM_GpuSession_stats()->paint_ticks == 300u * 10u);
    ASSERT_TRUE(FM_GpuSession_stats()->rest_ticks == 299u * 10u);
    ASSERT_TRUE(FM_GpuSession_stats()->rest_longest == 10u);
    ASSERT_TRUE(FM_GpuSession_stackUsed() == 0u); /* the fake ran on the host's stack */
    FM_GpuSession_close();
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
    ASSERT_EQ(client.closes, 1);
    ASSERT_EQ(client.closes_current, 1);
    ASSERT_EQ(egl.contexts, 0);
    ASSERT_EQ(egl.surfaces, 0);
    ASSERT_TRUE(stock_binding());
    ASSERT_EQ(egl.locks, egl.unlocks);
    ASSERT_EQ(egl.stock_composes, 0);
    /* Closed: stock composes on without us. */
    egl.calls = 0;
    compose(720, 480);
    ASSERT_EQ(egl.calls, 0u);
    ASSERT_EQ(client.draws, 300);
}

UTEST(session, an_output_of_another_size_gets_its_own_surface_once)
{
    unsigned int i;
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    for (i = 0; i < 100; ++i) {
        stock_output(REAR_MEMORY);
        compose(720, 480);
        stock_output(FINDER_MEMORY);
        compose(1024, 768);
        ASSERT_EQ(client.last.width, 1024u);
        ASSERT_EQ(client.last.height, 768u);
        ASSERT_TRUE(stock_binding());
    }
    ASSERT_EQ(egl.surfaces, 2);
    ASSERT_EQ(egl.contexts, 1);
    ASSERT_EQ(client.opens, 1);
    ASSERT_EQ(client.draws, 200);
    FM_GpuSession_close();
    ASSERT_EQ(egl.surfaces, 0);
    ASSERT_EQ(egl.contexts, 0);
}

UTEST(session, an_output_surface_is_the_memory_stock_named_for_that_output)
{
    const uint32_t refused = FM_GpuSession_stats()->alias_refused;
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    compose(720, 480);
    ASSERT_TRUE(client.drew_into == REAR_MEMORY);
    /* The eye comes near: the viewfinder, then the rear screen again. */
    stock_output(FINDER_MEMORY);
    compose(1024, 768);
    ASSERT_TRUE(client.drew_into == FINDER_MEMORY);
    stock_output(REAR_MEMORY);
    compose(720, 480);
    ASSERT_TRUE(client.drew_into == REAR_MEMORY);
    ASSERT_EQ(egl.surfaces, 2);
    /* An external display of the rear screen's size has other memory: the
     * rear screen's surface is not taken for it. */
    stock_output(HDMI_MEMORY);
    compose(720, 480);
    ASSERT_TRUE(client.drew_into == HDMI_MEMORY);
    ASSERT_EQ(egl.surfaces, 3);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_OPEN);
    /* Two outputs in one composition: the driver's address is the second's.
     * The first has its surface from before and is drawn; a new one could
     * not be made for it. */
    compose_at(720, 480, REAR_MEMORY);
    ASSERT_TRUE(client.drew_into == REAR_MEMORY);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_OPEN);
    FM_GpuSession_close();
    ASSERT_EQ(egl.surfaces, 0);

    /* Opened while stock composes two outputs: the first output's surface
     * would take the second's memory, so the session ends before it makes
     * one, with nothing left and stock's binding as it was. */
    reset();
    egl.alias = HDMI_MEMORY;
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    compose_at(720, 480, REAR_MEMORY);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
    ASSERT_EQ(FM_GpuSession_stats()->failed_step, (uint32_t)FM_GPU_STEP_ALIAS);
    ASSERT_EQ(FM_GpuSession_stats()->alias_refused, refused + 1u);
    ASSERT_EQ(client.draws, 0);
    ASSERT_EQ(egl.surfaces, 0);
    ASSERT_EQ(egl.contexts, 0);
    ASSERT_TRUE(stock_binding());
    FM_GpuSession_close();

    /* A body that tells no memory: one surface per size, as before. */
    reset();
    egl.alias = 0;
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    compose_at(720, 480, 0);
    compose_at(720, 480, 0);
    ASSERT_EQ(egl.surfaces, 1);
    ASSERT_EQ(client.draws, 2);
    FM_GpuSession_close();
}

UTEST(session, more_outputs_than_slots_drop_the_one_unused_longest)
{
    const uint32_t dropped = FM_GpuSession_stats()->surfaces_dropped;
    unsigned int i;
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    for (i = 0; i < 12; ++i) {
        stock_output(0x1000000u * (1u + i % 6u));
        compose(640 + 16 * (i % 6u), 480);
        ASSERT_TRUE(client.drew_into == 0x1000000u * (1u + i % 6u));
        ASSERT_TRUE(egl.surfaces <= 4);
        ASSERT_TRUE(stock_binding());
        ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_OPEN);
    }
    ASSERT_EQ(client.draws, 12);
    ASSERT_EQ(egl.surfaces, 4);
    ASSERT_EQ(FM_GpuSession_stats()->surfaces_dropped - dropped, 8u);
    FM_GpuSession_close();
    ASSERT_EQ(egl.surfaces, 0);
    ASSERT_EQ(egl.contexts, 0);
}

UTEST(session, stock_ending_its_display_ends_the_session_first)
{
    const uint32_t ends = FM_GpuSession_stats()->stock_ends;
    unsigned int state;
    /* Open with frames drawn, opened without a frame yet, and closed. */
    for (state = 0; state < 3; ++state) {
        reset();
        if (state < 2) ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
        if (state == 0) {
            compose(720, 480);
            compose(720, 480);
        }
        /* Stock's lock is held by the task that asked stock to end. */
        egl.lock = 1;
        egl.locks = egl.unlocks = 0;
        egl.calls = 0;
        FM_GpuSession_stockEnding();
        ASSERT_EQ(egl.locks, 0);
        ASSERT_EQ(egl.contexts, 0);
        ASSERT_EQ(egl.surfaces, 0);
        ASSERT_TRUE(stock_binding());
        ASSERT_EQ(client.closes, client.opens);
        ASSERT_EQ(client.closes_current, state == 0 ? 1 : 0);
        if (state == 2) {
            ASSERT_EQ(egl.calls, 0u);
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
        } else {
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
            ASSERT_EQ(FM_GpuSession_stats()->failed_step, (uint32_t)FM_GPU_STEP_STOCK_END);
        }
        /* Stock destroys its own objects and its display; nothing of ours
         * is touched after that, whatever comes. */
        egl.ended = 1;
        egl.lock = 0;
        egl.calls = 0;
        FM_GpuSession_close();
        ASSERT_EQ(egl.calls, 0u);
        ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
        ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), -1);
        ASSERT_EQ(egl.calls, 0u);
    }
    ASSERT_EQ(FM_GpuSession_stats()->stock_ends - ends, 3u);
    /* Stock's display is there again (another start): a session opens. */
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    FM_GpuSession_close();
}

/* The camera is switched off: from stock's first sign the session draws nothing, what it made is
 * destroyed at the next composition while stock's display is whole, and
 * nothing opens. */
UTEST(session, the_first_sign_of_a_power_off_ends_the_session_and_nothing_draws_after_it)
{
    unsigned int state, inside;
    /* Open with frames drawn, and opened without a frame yet. */
    for (state = 0; state < 2; ++state) {
        /* The sign comes between two compositions, or inside one (after
         * the session prepared its frame, before it draws). */
        for (inside = 0; inside < 2; ++inside) {
            const struct FM_GpuSessionStats *stats = FM_GpuSession_stats();
            uint32_t ended = stats->off_ended, seen = stats->off_compositions;
            uint32_t refused = stats->off_refused, frames;
            int draws;
            reset();
            ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
            ASSERT_EQ(FM_GpuSession_stockOff(), 0);
            if (state == 0) {
                compose(720, 480);
                compose(720, 480);
                ASSERT_EQ(client.draws, 2);
            }
            draws = client.draws;
            frames = stats->frames;
            egl.locks = egl.unlocks = 0;
            if (inside) {
                egl.lock = 1;
                FM_GpuSession_painting(STOCK_SURFACE, 720, 480);
                egl.off = 1;
                FM_GpuSession_painted(STOCK_SURFACE, 720, 480, egl.alias);
                egl.lock = 0;
            } else {
                egl.off = 1;
                compose(720, 480);
            }
            ASSERT_EQ(FM_GpuSession_stockOff(), 1);
            /* Nothing drawn, everything destroyed, stock's binding back,
             * under the lock the composing task already holds. */
            ASSERT_EQ(client.draws, draws);
            ASSERT_EQ(stats->frames, frames);
            ASSERT_EQ(egl.contexts, 0);
            ASSERT_EQ(egl.surfaces, 0);
            ASSERT_TRUE(stock_binding());
            ASSERT_EQ(egl.locks, 0);
            ASSERT_EQ(client.closes, client.opens);
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
            ASSERT_EQ(stats->failed_step, (uint32_t)FM_GPU_STEP_STOCK_OFF);
            ASSERT_EQ(stats->off_ended - ended, 1u);
            ASSERT_EQ(stats->off_compositions - seen, inside ? 0u : 1u);
            /* Stock goes on composing while it switches off: no EGL call of
             * ours in any of them. */
            egl.calls = 0;
            compose(720, 480);
            compose(960, 640);
            ASSERT_EQ(egl.calls, 0u);
            ASSERT_EQ(client.draws, draws);
            ASSERT_EQ(stats->off_ended - ended, 1u);
            /* Stock's own end finds nothing left. */
            egl.lock = 1;
            FM_GpuSession_stockEnding();
            egl.lock = 0;
            ASSERT_EQ(egl.calls, 0u);
            /* The client closes (short: nothing left to destroy) and
             * cannot open again. */
            FM_GpuSession_close();
            ASSERT_EQ(egl.calls, 0u);
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
            ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), -1);
            ASSERT_EQ(egl.calls, 0u);
            ASSERT_EQ(client.opens, client.closes);
            ASSERT_EQ(stats->off_refused - refused, 1u);
            ASSERT_EQ(stats->failed_step, (uint32_t)FM_GPU_STEP_STOCK_OFF);
        }
    }
    /* Route IMAGE: a frame that was asked for is not drawn either. */
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_IMAGE, &the_client, 0), 0);
    FM_GpuSession_setPicture(&state);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    FM_GpuSession_invalidate();
    egl.off = 1;
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    ASSERT_EQ(egl.contexts, 0);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
    FM_GpuSession_close();
    /* No sign: the session asks at every composition and goes on. */
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    egl.off_asked = 0;
    compose(720, 480);
    compose(720, 480);
    ASSERT_TRUE(egl.off_asked >= 4);
    ASSERT_EQ(client.draws, 2);
    FM_GpuSession_close();
}

UTEST(session, the_drivers_memory_refuses_an_open_and_ends_a_session_below_the_floor)
{
    struct FM_GpuClient demanding = the_client;
    const uint32_t refused = FM_GpuSession_stats()->memory_refused;
    const struct FM_GpuSessionStats *stats = FM_GpuSession_stats();
    demanding.pool_bytes = 1u << 20;
    demanding.heap_bytes = 64u << 10;
    demanding.pool_floor = 256u << 10;
    reset();
    egl.memory_told = 1;
    egl.memory = (struct FM_GpuDriverMemory){9u << 20, (1u << 20) - 4u, 1u << 20};
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &demanding, 0), -1);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
    ASSERT_EQ(stats->failed_step, (uint32_t)FM_GPU_STEP_MEMORY);
    egl.memory = (struct FM_GpuDriverMemory){9u << 20, 8u << 20, (64u << 10) - 8u};
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &demanding, 0), -1);
    ASSERT_EQ(stats->memory_refused - refused, 2u);
    ASSERT_EQ(egl.calls, 0u);
    ASSERT_EQ(egl.locks, 0);
    /* Enough: it opens, and the frames record what they see. */
    egl.memory = (struct FM_GpuDriverMemory){9u << 20, 8u << 20, 1u << 20};
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &demanding, 0), 0);
    ASSERT_EQ(stats->failed_step, 0u);
    ASSERT_EQ(stats->memory_open.pool_largest, 8u << 20);
    compose(720, 480);
    egl.memory = (struct FM_GpuDriverMemory){7u << 20, 6u << 20, 900u << 10};
    compose(720, 480);
    egl.memory = (struct FM_GpuDriverMemory){8u << 20, 7u << 20, 950u << 10};
    compose(720, 480);
    ASSERT_EQ(client.draws, 3);
    ASSERT_EQ(stats->memory_min.pool_free, 7u << 20);
    ASSERT_EQ(stats->memory_min.pool_largest, 6u << 20);
    ASSERT_EQ(stats->memory_min.heap_free, 900u << 10);
    ASSERT_EQ(stats->memory_frame.pool_free, 8u << 20);
    /* Stock's pictures take the pool: below the floor the session goes,
     * before the frame, with nothing left. */
    egl.memory = (struct FM_GpuDriverMemory){2u << 20, (256u << 10) - 4u, 950u << 10};
    compose(720, 480);
    ASSERT_EQ(client.draws, 3);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
    ASSERT_EQ(stats->failed_step, (uint32_t)FM_GPU_STEP_MEMORY);
    ASSERT_EQ(egl.contexts, 0);
    ASSERT_EQ(egl.surfaces, 0);
    ASSERT_EQ(client.closes, 1);
    /* The client is told, once, under the lock; a close it asks for
     * itself tells nothing. */
    ASSERT_EQ(client.ended, 1);
    ASSERT_EQ(client.ended_unlocked, 0);
    ASSERT_TRUE(stock_binding());
    egl.memory = (struct FM_GpuDriverMemory){9u << 20, 8u << 20, 1u << 20};
    FM_GpuSession_close();
    ASSERT_EQ(client.ended, 1);
    ASSERT_EQ(stats->memory_closed.pool_free, 2u << 20);
    /* A body that tells nothing refuses nothing. */
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &demanding, 0), 0);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    ASSERT_EQ(stats->memory_open.pool_free, 0u);
    FM_GpuSession_close();
}

UTEST(session, image_route_draws_only_when_asked_and_follows_the_picture)
{
    int first_picture, second_picture;
    unsigned int i;
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_IMAGE, &the_client, 0), 0);
    /* No picture yet: nothing is made. */
    compose(720, 480);
    ASSERT_EQ(egl.calls, 0u);
    FM_GpuSession_setPicture(&first_picture);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    ASSERT_EQ(client.last.route, (uint32_t)FM_GPU_ROUTE_IMAGE);
    ASSERT_EQ(client.last.fresh, 1u);
    ASSERT_EQ(client.last.width, 320u);
    ASSERT_EQ(client.last.height, 96u);
    ASSERT_TRUE(egl.last_image == &first_picture);
    /* Retained: stock composes without a frame of ours. */
    for (i = 0; i < 50; ++i)
        compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    for (i = 0; i < 300; ++i) {
        FM_GpuSession_invalidate();
        compose(720, 480);
        ASSERT_TRUE(stock_binding());
    }
    ASSERT_EQ(client.draws, 301);
    ASSERT_EQ(client.last.fresh, 0u);
    ASSERT_EQ(egl.image_surfaces, 1);
    /* Another picture: the old one's surface is gone when the call returns. */
    FM_GpuSession_setPicture(0);
    ASSERT_EQ(egl.image_surfaces, 0);
    ASSERT_TRUE(stock_binding());
    compose(720, 480);
    ASSERT_EQ(client.draws, 301);
    FM_GpuSession_setPicture(&second_picture);
    compose(720, 480);
    ASSERT_EQ(client.draws, 302);
    ASSERT_EQ(client.last.fresh, 1u);
    ASSERT_TRUE(egl.last_image == &second_picture);
    ASSERT_EQ(client.opens, 1);
    ASSERT_EQ(egl.contexts, 1);
    FM_GpuSession_close();
    ASSERT_EQ(client.closes_current, 1);
    ASSERT_EQ(egl.surfaces, 0);
    ASSERT_EQ(egl.contexts, 0);
    ASSERT_TRUE(stock_binding());
    ASSERT_EQ(egl.stock_composes, 0);
}

UTEST(session, a_close_before_any_composition_touches_nothing)
{
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    FM_GpuSession_close();
    ASSERT_EQ(egl.calls, 0u);
    ASSERT_EQ(client.closes, 0);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
}

/* Fail EGL call number `at` of a session's frame number `frame` (0 is the
 * one that opens). Returns the calls a frame without a failure makes. */
static unsigned int fail_one(uint32_t route, unsigned int frame, unsigned int at, int *picture)
{
    const uint32_t refused = FM_GpuSession_stats()->refused;
    unsigned int i, calls, draws;
    reset();
    if (FM_GpuSession_open(route, &the_client, picture)) return 0;
    for (i = 0; i < frame; ++i) {
        FM_GpuSession_invalidate();
        compose(720, 480);
    }
    egl.calls = 0;
    egl.fail_at = at;
    FM_GpuSession_invalidate();
    compose(720, 480);
    calls = egl.calls;
    if (egl.fail_at && egl.fail_at <= calls) {
        /* The call failed. */
        egl.fail_at = 0;
        if ((int)FM_GpuSession_state() != FM_GPU_SESSION_UNAVAILABLE) return 0;
        if (FM_GpuSession_stats()->refused != refused + 1u) return 0;
        if (!FM_GpuSession_stats()->failed_step || FM_GpuSession_stats()->failed_egl != BAD_ALLOC) return 0;
        if (FM_GpuSession_stats()->failed_frame != FM_GpuSession_stats()->frames) return 0;
        if (egl.contexts || egl.surfaces || !stock_binding()) return 0;
        /* The client was told once if it had opened. */
        if (client.closes != client.opens) return 0;
        /* No second try, however often stock composes. */
        egl.calls = 0;
        draws = client.draws;
        for (i = 0; i < 20; ++i) {
            FM_GpuSession_invalidate();
            compose(720, 480);
        }
        if (egl.calls || client.draws != (int)draws) return 0;
        if (FM_GpuSession_open(route, &the_client, picture) != -1) return 0;
        calls = 0xffffu;
    }
    FM_GpuSession_close();
    if ((int)FM_GpuSession_state() != FM_GPU_SESSION_CLOSED) return 0;
    if (egl.contexts || egl.surfaces || !stock_binding() || egl.locks != egl.unlocks ||
        egl.stock_composes || client.closes != client.opens)
        return 0;
    return calls;
}

UTEST(session, every_failed_egl_call_ends_the_session_cleanly)
{
    static int picture;
    const uint32_t routes[2] = {FM_GPU_ROUTE_OUTPUT, FM_GPU_ROUTE_IMAGE};
    unsigned int r, frame, at, calls, failed = 0;
    for (r = 0; r < 2; ++r)
        for (frame = 0; frame < 2; ++frame) {
            calls = fail_one(routes[r], frame, 0, &picture);
            ASSERT_TRUE(calls > 8u && calls < 40u);
            for (at = 1; at <= calls; ++at) {
                ASSERT_EQ(fail_one(routes[r], frame, at, &picture), 0xffffu);
                ++failed;
            }
        }
    ASSERT_TRUE(failed > 50u);
    /* And the session opens again after such an end. */
    reset();
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    FM_GpuSession_close();
}

UTEST(session, a_client_refusal_a_gl_error_a_stack_or_a_binding_ends_it)
{
    unsigned int variant;
    for (variant = 0; variant < 5; ++variant) {
        uint32_t step;
        reset();
        ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
        if (variant != 0 && variant != 3) compose(720, 480);
        if (variant == 0) client.open_result = -1;
        if (variant == 1) client.draw_result = -1;
        if (variant == 2) egl.gl_error = 0x505;
        if (variant == 3) egl.refuse_stack = 1;
        if (variant == 4) egl.break_binding = 1;
        compose(720, 480);
        egl.break_binding = 0;
        ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
        step = FM_GpuSession_stats()->failed_step;
        if (variant == 0) ASSERT_EQ(step, (uint32_t)FM_GPU_STEP_CLIENT_OPEN);
        if (variant == 1) ASSERT_EQ(step, (uint32_t)FM_GPU_STEP_CLIENT_DRAW);
        if (variant == 2) {
            ASSERT_EQ(step, (uint32_t)FM_GPU_STEP_FINISH);
            ASSERT_EQ(FM_GpuSession_stats()->failed_gl, 0x505u);
        }
        if (variant == 3) ASSERT_EQ(step, (uint32_t)FM_GPU_STEP_STACK);
        if (variant == 4) {
            ASSERT_EQ(step, (uint32_t)FM_GPU_STEP_BINDING);
            egl.vg_context = STOCK_CONTEXT;
        }
        ASSERT_EQ(egl.contexts, 0);
        ASSERT_EQ(egl.surfaces, 0);
        ASSERT_EQ(client.closes, client.opens);
        ASSERT_TRUE(FM_GpuSession_stepName(step)[0] != '?');
        FM_GpuSession_close();
        ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
        ASSERT_TRUE(stock_binding());
    }
}

/* A resting session (the client's page is hidden): what it made stays, no
 * call reaches the driver at stock's compositions, and it draws again with
 * the same context. */
UTEST(session, a_resting_session_keeps_its_context_and_calls_nothing)
{
    const struct FM_GpuSessionStats *stats = FM_GpuSession_stats();
    const uint32_t opened = stats->opened, rests = stats->rests, resumes = stats->resumes;
    const uint32_t passed = stats->rest_compositions;
    unsigned int i;
    reset();
    /* Nothing to rest or resume without an open session. */
    ASSERT_EQ(FM_GpuSession_rest(), -1);
    ASSERT_EQ(FM_GpuSession_resume(), -1);
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    /* Not before its context is made. */
    ASSERT_EQ(FM_GpuSession_rest(), -1);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    ASSERT_EQ(FM_GpuSession_rest(), 0);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_RESTING);
    ASSERT_EQ(FM_GpuSession_rest(), -1);
    egl.calls = 0;
    for (i = 0; i < 50; ++i) compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    ASSERT_EQ(egl.calls, 0u);
    ASSERT_EQ(egl.contexts, 1);
    ASSERT_EQ(egl.surfaces, 1);
    ASSERT_EQ(client.closes, 0);
    ASSERT_TRUE(stock_binding());
    ASSERT_EQ(stats->rest_compositions - passed, 50u);
    /* A second open is refused while it rests. */
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), -1);
    ASSERT_EQ(FM_GpuSession_resume(), 0);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_OPEN);
    compose(720, 480);
    ASSERT_EQ(client.draws, 2);
    ASSERT_EQ(client.opens, 1);
    ASSERT_EQ(egl.contexts, 1);
    ASSERT_EQ(stats->opened - opened, 1u);
    ASSERT_EQ(stats->rests - rests, 1u);
    ASSERT_EQ(stats->resumes - resumes, 1u);
    ASSERT_TRUE(stock_binding());
    FM_GpuSession_close();
    ASSERT_EQ(egl.contexts, 0);
    ASSERT_EQ(egl.surfaces, 0);
}

/* A client with no page yet (opened ahead of the first one) answers its
 * first frame with FM_GPU_DRAW_REST: the context is made and the session
 * rests. */
UTEST(session, a_draw_that_asks_for_it_leaves_the_session_resting)
{
    reset();
    client.draw_result = FM_GPU_DRAW_REST;
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &the_client, 0), 0);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_RESTING);
    ASSERT_EQ(egl.contexts, 1);
    ASSERT_TRUE(stock_binding());
    compose(720, 480);
    compose(720, 480);
    ASSERT_EQ(client.draws, 1);
    client.draw_result = 0;
    ASSERT_EQ(FM_GpuSession_resume(), 0);
    compose(720, 480);
    ASSERT_EQ(client.draws, 2);
    ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_OPEN);
    ASSERT_EQ(egl.contexts, 1);
    FM_GpuSession_close();
    ASSERT_EQ(egl.contexts, 0);
}

/* Whatever ends an open session ends a resting one, with nothing left in
 * the driver: its owner's close, stock ending its display, the first sign
 * of a power off, and stock's pictures taking the pool below the resting
 * floor. */
UTEST(session, a_resting_session_ends_as_an_open_one_and_returns_its_memory)
{
    const struct FM_GpuSessionStats *stats = FM_GpuSession_stats();
    struct FM_GpuClient kept = the_client;
    unsigned int how;
    kept.pool_floor = 256u << 10;
    kept.rest_floor = 2u << 20;
    for (how = 0; how < 4; ++how) {
        const uint32_t ended = stats->rest_ended;
        reset();
        egl.memory_told = 1;
        egl.memory = (struct FM_GpuDriverMemory){9u << 20, 8u << 20, 1u << 20};
        ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &kept, 0), 0);
        compose(720, 480);
        ASSERT_EQ(FM_GpuSession_rest(), 0);
        /* Above the open session's floor, below the resting one's: an open
         * session would draw on, a resting one goes. */
        compose(720, 480);
        ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_RESTING);
        switch (how) {
        case 0:
            FM_GpuSession_close();
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_CLOSED);
            ASSERT_EQ(client.ended, 0);
            break;
        case 1:
            egl.lock = 1;
            FM_GpuSession_stockEnding();
            egl.lock = 0;
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
            ASSERT_EQ(stats->failed_step, (uint32_t)FM_GPU_STEP_STOCK_END);
            break;
        case 2:
            egl.off = 1;
            compose(720, 480);
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
            break;
        default:
            egl.memory = (struct FM_GpuDriverMemory){3u << 20, (2u << 20) - 4u, 1u << 20};
            compose(720, 480);
            ASSERT_EQ((int)FM_GpuSession_state(), FM_GPU_SESSION_UNAVAILABLE);
            ASSERT_EQ(stats->failed_step, (uint32_t)FM_GPU_STEP_MEMORY);
            ASSERT_EQ(stats->rest_ended - ended, 1u);
            ASSERT_EQ(client.ended, 1);
            break;
        }
        ASSERT_EQ(client.draws, 1);
        ASSERT_EQ(egl.contexts, 0);
        ASSERT_EQ(egl.surfaces, 0);
        ASSERT_EQ(client.closes, 1);
        ASSERT_TRUE(stock_binding());
        /* Nothing rests or resumes after it. */
        ASSERT_EQ(FM_GpuSession_resume(), -1);
        egl.off = 0;
        FM_GpuSession_close();
    }
    /* An open session at the same memory draws on. */
    reset();
    egl.memory_told = 1;
    egl.memory = (struct FM_GpuDriverMemory){3u << 20, (2u << 20) - 4u, 1u << 20};
    ASSERT_EQ(FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &kept, 0), 0);
    compose(720, 480);
    compose(720, 480);
    ASSERT_EQ(client.draws, 2);
    FM_GpuSession_close();
}

UTEST_MAIN()
