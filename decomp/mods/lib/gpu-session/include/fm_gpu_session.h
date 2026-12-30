#ifndef FM_GPU_SESSION_H
#define FM_GPU_SESSION_H

/* A kept OpenGL ES session on a body whose stock firmware owns the graphics
 * unit and composes its display with it.
 *
 * The session is a GLES context of the mod's own beside stock's context. It
 * is created once, at the first of stock's compositions after the open, kept
 * across stock's compositions, and destroyed by the close. Frames are drawn
 * on stock's composing task, inside stock's composition and under the lock
 * stock holds there, by the client's draw function, with the calls of
 * fm_gles.h. Before every frame stock's binding (API, context, surfaces) is
 * saved; after it the binding is put back and compared.
 *
 * Two routes put a frame into what stock presents, with no copy through
 * memory:
 *
 *   FM_GPU_ROUTE_IMAGE   the target is the image of a picture stock paints
 *       (fm_stock_display_image.h). The frame is retained: stock paints the
 *       picture at every composition, in its layer order, and a frame is
 *       drawn only after FM_GpuSession_invalidate. It is drawn before stock
 *       paints, so it shows in the same composition. The picture's first
 *       row is GL row 0: the client draws top first.
 *   FM_GPU_ROUTE_OUTPUT  the target is the output stock has just painted,
 *       in the output's own pixels. Nothing is retained: stock clears the
 *       output at every composition, so the client draws at every one, over
 *       everything stock painted.
 *
 * One frame at most per composition and output. Nothing here waits or
 * retries: the first call that fails (an EGL error, a GL error after the
 * client's drawing, a binding that did not come back, a client that answers
 * below zero) restores stock's binding, destroys what the session made and
 * leaves the state FM_GPU_SESSION_UNAVAILABLE until the client closes. The
 * client then draws another way.
 *
 * What ends a session besides a failed call: the camera being switched off
 * (at stock's first sign of it, the first composition after it destroys
 * the session's objects and draws nothing, and no session opens from then
 * on; should stock reach the end of its own display with a session still
 * there, its objects are destroyed before stock's), an output whose memory a new surface would not be (stock
 * composing two outputs at once), and the driver's memory falling below the
 * client's floor. A change of output (rear screen to viewfinder and back)
 * does not: stock replaces only its own surface, and the session keeps one
 * surface per output it has drawn onto.
 *
 * A session can rest (FM_GpuSession_rest): the context, the surfaces and
 * the client's GL objects stay in the driver, and nothing else of the
 * session happens. A composition of stock's then runs as if there were no
 * session: no EGL or GL call, no binding saved, no client function; only
 * the driver's memory is read, without its locks, and the camera's power
 * switch is asked. A client whose page comes and goes rests between two
 * showings instead of closing, so that the next showing draws at once with
 * the textures it has. What ends an open session ends a resting one (the
 * camera switched off, stock ending its display, the driver's memory
 * below the client's resting floor): its objects are destroyed at that
 * composition and the client is told as always.
 *
 * Open, close, rest, resume, setPicture and the state are for the task that owns the
 * client's page (stock's display task); they never run inside a client
 * function. Compositions are stock's: a client that wants a frame now asks
 * stock for a composition (FM_StockDisplay_imagesCompose). A client that
 * wants frame after frame asks with FM_StockDisplay_imagesComposeIfFree,
 * once per turn of the task, lets stock's messages run between two
 * requests, and stops asking for good when FM_GpuSession_stockOff answers
 * 1 or its session became unavailable: stock's display update waits for
 * the same free moment a request takes, and stock's power off waits for
 * that update. */

#include <stdint.h>

enum {
    FM_GPU_ROUTE_IMAGE = 1,
    FM_GPU_ROUTE_OUTPUT = 2,
};

enum FM_GpuSessionState {
    FM_GPU_SESSION_CLOSED = 0,
    /* Opened; the context is made at the next composition. */
    FM_GPU_SESSION_WAITING = 1,
    /* The context exists and frames are drawn. */
    FM_GPU_SESSION_OPEN = 2,
    /* A call failed (FM_GpuSession_stats names it). Nothing of the session
     * is left in the driver; close to acknowledge. */
    FM_GPU_SESSION_UNAVAILABLE = 3,
    /* The context and the client's objects exist and nothing is drawn
     * (FM_GpuSession_rest), until FM_GpuSession_resume. */
    FM_GPU_SESSION_RESTING = 4,
};

/* What one frame is drawn into. The context is current on it, the viewport
 * is not set. Rows run bottom to top as GLES has them. */
struct FM_GpuFrame {
    uint32_t route;
    /* The target's pixels. Route IMAGE: the picture's. Route OUTPUT: the
     * output stock composes now (a rear screen and a viewfinder differ). */
    uint32_t width, height;
    /* Frames the session drew before this one. */
    uint32_t index;
    /* Route IMAGE: nonzero when the target's content is not the client's
     * last frame (the first frame, a new picture). */
    uint32_t fresh;
};

/* The driver's two memories. A body that does not know one leaves its
 * numbers 0.
 *   pool: the graphics unit's memory (textures, vertex buffers, images;
 *       stock's own pictures live there too): bytes free in all and in the
 *       largest free piece.
 *   heap: the C heap the driver takes its records and command buffers from
 *       (the firmware's own): bytes it can still give. */
struct FM_GpuDriverMemory {
    uint32_t pool_free, pool_largest, heap_free;
};

/* The client's functions, all on stock's composing task except a close with
 * current == 0, which may come on the task that closes. Each runs on the
 * stack the client lent. */
struct FM_GpuClient {
    /* Once, with the context current for the first time: create GL objects.
     * 0, or below zero to end the session as unavailable. */
    int (*open)(void *self);
    /* Draw one frame. 0, below zero to end the session as unavailable, or
     * FM_GPU_DRAW_REST when the client has nothing to show from here on:
     * the frame ends as any other and the session rests from it on, as
     * after FM_GpuSession_rest (a client that opens a session ahead of its
     * first page creates its objects in `open` and answers this). */
    int (*draw)(void *self, const struct FM_GpuFrame *frame);
    /* The session ends. current != 0: the context is current, delete the GL
     * objects. current == 0: the context could not be made current and its
     * objects go with it; make no GL call. Called only after open ran. A
     * resting session ends the same way. */
    void (*close)(void *self, int current);
    void *self;
    /* The stack the client's functions and the driver under them run on:
     * stock's composing task has little of its own. 16-byte aligned. */
    void *stack;
    uint32_t stack_bytes;
    /* The driver memory the session and the client's objects need (0: no
     * demand): an open is refused while the pool's largest free piece or
     * the heap's free bytes are below these. On a body that tells no
     * memory nothing is refused. */
    uint32_t pool_bytes, heap_bytes;
    /* While the session is open: when the pool's largest free piece falls
     * below this, the session ends as unavailable and gives its memory
     * back (stock's own pictures come from the same pool, and stock has no
     * way to wait for memory). 0: never. */
    uint32_t pool_floor;
    /* While the session rests: the same for a resting session, which holds
     * memory for a page that is not shown and so gives way earlier. 0: the
     * floor above. */
    uint32_t rest_floor;
    /* Optional. The session ended by itself and is unavailable: a failed
     * call, the driver's memory, stock ending its display, a power off
     * (FM_GpuSession_stats tells the step). On the task it ended on, the
     * lock held, after `close`; make no GL call. Not called for
     * FM_GpuSession_close. */
    void (*ended)(void *self);
};

/* Steps of a frame, an open or a close, for FM_GpuSessionStats.failed_step. */
enum {
    FM_GPU_STEP_NONE = 0,
    FM_GPU_STEP_NAMES,          /* a GL or EGL routine is not in the firmware */
    FM_GPU_STEP_STACK,          /* the lent stack was refused */
    FM_GPU_STEP_SAVE,           /* reading stock's binding */
    FM_GPU_STEP_CONFIG,         /* the config of stock's surface */
    FM_GPU_STEP_IMAGE_SURFACE,  /* the pbuffer of the picture's image */
    FM_GPU_STEP_OUTPUT_SURFACE, /* the surface over the output */
    FM_GPU_STEP_BIND,           /* binding the GLES API */
    FM_GPU_STEP_CONTEXT,        /* creating the context */
    FM_GPU_STEP_CURRENT,        /* making the context current on the target */
    FM_GPU_STEP_CLIENT_OPEN,
    FM_GPU_STEP_CLIENT_DRAW,
    FM_GPU_STEP_FINISH,         /* glFinish, and the GL error after the frame */
    FM_GPU_STEP_RELEASE,        /* taking the context off the target */
    FM_GPU_STEP_RESTORE,        /* stock's API back */
    FM_GPU_STEP_BINDING,        /* stock's binding differs from the saved one */
    FM_GPU_STEP_DESTROY,        /* destroying a surface or the context */
    FM_GPU_STEP_ALIAS,          /* route OUTPUT: a new surface would not be this output's memory */
    FM_GPU_STEP_STOCK_END,      /* stock ended its own display, context and surfaces */
    FM_GPU_STEP_MEMORY,         /* the driver's memory is too short to open */
    FM_GPU_STEP_STOCK_OFF,      /* the camera is being switched off */
    FM_GPU_STEP_COUNT
};

/* A draw function's answer: the session rests from this frame on. */
#define FM_GPU_DRAW_REST 1

#define FM_GPU_SESSION_TICKS 256u

/* Counters since the mod started, for checks, logs and emulator runs. */
struct FM_GpuSessionStats {
    uint32_t state;
    uint32_t route;
    uint32_t opens, opened, closed, refused; /* open calls; contexts made; sessions ended; ended unavailable */
    uint32_t paintings, painteds;            /* stock's compositions seen at the two places, per output */
    uint32_t frames, frames_image, frames_output;
    uint32_t skipped;                        /* compositions with a session and no frame due */
    uint32_t surfaces;                       /* target surfaces created */
    uint32_t binding_match, binding_miss;
    uint32_t egl_calls;
    /* EGL errors while a session was being destroyed. */
    uint32_t close_errors;
    /* The first failure of the last session: the step, eglGetError and
     * glGetError there, and the frame index. */
    uint32_t failed_step, failed_egl, failed_gl, failed_frame;
    /* The step under way; FM_GPU_STEP_NONE between frames. A dump taken
     * while the composing task hangs names the step. */
    uint32_t step;
    /* The last frame's target. */
    uint32_t width, height;
    /* Stock's page-table count at the first frame, its range since, and at
     * the last frame; 0 on a body without that count. */
    uint32_t pages_first, pages_min, pages_max, pages_last;
    /* Stock ended its display with or without a session open; outputs
     * refused because a new surface would not have been their memory;
     * output surfaces destroyed to make room for another output. */
    uint32_t stock_ends, alias_refused, surfaces_dropped;
    /* Opens refused because the driver's memory was short. */
    uint32_t memory_refused;
    /* Sessions ended at a composition because the camera is being switched
     * off, opens refused for it, and compositions seen after it (none of
     * them drawn into). */
    uint32_t off_ended, off_refused, off_compositions;
    /* The driver's memory (0s on a body that does not tell): at the last
     * open call, the least seen at a frame since that open, at the last
     * frame, and after the last close. */
    struct FM_GpuDriverMemory memory_open, memory_min, memory_frame, memory_closed;
    /* The provider's counter at the begin and the end of the newest
     * FM_GPU_SESSION_TICKS frames (slot: frame index modulo that), its
     * claimed frequency (0 when the body does not say), and the kernel's
     * milliseconds at the first and the last frame. */
    uint32_t tick_hz;
    uint32_t first_ms, last_ms;
    /* Where a composition's time goes while a route OUTPUT session draws,
     * in the provider's counter, summed since the last open: stock's own
     * painting of an output (from before it paints until the session's
     * frame begins), over `paint_count` compositions; and from the end of
     * a frame to the next composition's painting (stock's copy to the
     * panel memory, its wait for the display, and the wait for the next
     * request), over `rest_count` of them, with the longest. The frames
     * themselves are begin[] and end[]. */
    uint32_t paint_count, rest_count;
    uint64_t paint_ticks, rest_ticks, rest_longest;
    /* Times a session came to rest and was resumed, resting sessions that
     * ended at a composition (the driver's memory, the camera switched
     * off, stock ending its display), and compositions that passed a
     * resting session (none of them touched the driver). */
    uint32_t rests, resumes, rest_ended, rest_compositions;
    uint64_t begin[FM_GPU_SESSION_TICKS], end[FM_GPU_SESSION_TICKS];
    /* The counter when stock began to paint the output a frame was drawn
     * on after it (0: the frame had no painting before it), same slots. */
    uint64_t painting[FM_GPU_SESSION_TICKS];
};

/* Open a session on `route` for `client` (kept by reference until the
 * close). Route IMAGE draws into `picture`, what FM_StockDisplay_imageCreate
 * returned (0: none yet, see FM_GpuSession_setPicture); route OUTPUT takes
 * 0. Returns 0 and the state FM_GPU_SESSION_WAITING, or -1 when a session is
 * open, the body has no provider, a routine is missing or an argument is
 * wrong, or the driver's memory is below the client's demand (then
 * FM_GpuSession_stats names FM_GPU_STEP_MEMORY as the failed step); then
 * nothing else changed. */
int FM_GpuSession_open(uint32_t route, const struct FM_GpuClient *client, void *picture);

/* Route IMAGE: draw a frame at stock's next composition. */
void FM_GpuSession_invalidate(void);

/* Route IMAGE: another picture is the target from the next frame on, or
 * none (0). Returns when nothing of the session refers to the old picture
 * any more, so the caller may destroy it. It waits for a composition under
 * way. */
void FM_GpuSession_setPicture(void *picture);

/* End the session: the client's close, then the session's surfaces and its
 * context are destroyed, on the caller's task, under stock's display lock
 * (it waits for a composition under way). When it returns the driver holds
 * nothing of the session and no client function runs again. Safe in every
 * state. */
void FM_GpuSession_close(void);

/* Rest an open session: from the return on no composition draws, calls the
 * driver or runs a client function, and what the session and the client
 * made stays (the context, the surfaces, the client's GL objects; the lent
 * stack stays lent). It waits for a composition under way. 0, or -1 when
 * the session is not open (closed, waiting for its first composition,
 * unavailable): nothing changed then. */
int FM_GpuSession_rest(void);

/* Draw again from stock's next composition on, with everything the session
 * rested with. 0, or -1 when no session rests (it ended meanwhile, and is
 * unavailable until the close): nothing changed then. */
int FM_GpuSession_resume(void);

/* The client's functions run under stock's display lock. A client that
 * changes what its draw function reads on another task takes the same lock
 * around the change (and FM_GpuSession_invalidate inside it), briefly, and
 * never across a call that sleeps or takes the lock itself (stock's picture
 * calls, FM_GpuSession_close, FM_GpuSession_setPicture). Not on the
 * composing task. */
void FM_GpuSession_lock(void);
void FM_GpuSession_unlock(void);

enum FM_GpuSessionState FM_GpuSession_state(void);
/* 1 from stock's first sign that the camera is being switched off, and for
 * good (0 on a body that does not tell). A client that asks for
 * compositions stops asking when this is 1; it may close its session then
 * (the close is short and takes stock's display lock long before stock's
 * power off needs it), and it leaves its pictures to stock. Any task. */
int FM_GpuSession_stockOff(void);
const struct FM_GpuSessionStats *FM_GpuSession_stats(void);
/* The clock of the statistics' first_ms and last_ms, now: a client measures
 * its frames against it. */
uint32_t FM_GpuSession_milliseconds(void);
/* The driver's memory now, read without its locks; 1, or 0 on a body that
 * does not tell (then *out is unchanged). */
int FM_GpuSession_memory(struct FM_GpuDriverMemory *out);
/* The most bytes of the lent stack used so far in this session. */
uint32_t FM_GpuSession_stackUsed(void);
/* A name for a step, for a log. */
const char *FM_GpuSession_stepName(uint32_t step);

#endif
