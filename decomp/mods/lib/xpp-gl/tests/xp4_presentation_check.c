/* X-Processor 4 GL output: a frame that changes nothing is acknowledged as presented, and its
 * after_present comes at the next output boundary. A presentation clock waits for that
 * acknowledgment: a sheet's first frame leaves the screen as it was, so without it the sheet
 * never moves (X-T3 5.11 emulator: laid out 36, presented 34, and no further step). */
#include <assert.h>
#include <string.h>
#define XP4_TARGET 1
static unsigned int scanout_frames; /* a body whose displays scan frame buffers of their own: 1 */
#define XP4_GL_SCANOUT_FRAMES scanout_frames
#include "../xp4/gl.c"

const unsigned int xpp_gl_ack_deferred = 1;

static void (*posted[8])(void);
static unsigned int posted_count;
static unsigned int published, acknowledged, redraw_requests;
static unsigned int presented_calls, after_present_calls, empty_events, boundary_events;
static int empty_damage;
static unsigned int words[XPP_OSD_PUBLISH_WIDTH * FM_VIEWPORT_HEIGHT];
static unsigned int stack[FM_STACK_BYTES / 4u];
static struct FM_GLDisplay display;

int dispatch_get_milliseconds(int *milliseconds) { *milliseconds = 1000; return 0; }
int dispatch_delay_request(int request) { (void)request; return 0; }
static unsigned int gpu_busy, gpu_waits;                 /* drawn, and not waited for yet */
void gles_finish(void) { gpu_busy = 0; ++gpu_waits; }
int vglib_egl_lock(void) { return 0; }
int vglib_egl_unlock(void) { return 0; }
void FM_Tasks_callOnStack(void *stack_top, void (*function)(void *), void *context)
{
    (void)stack_top;
    function(context);
}
void *x70_malloc_stock(unsigned int bytes) { assert(bytes == sizeof stack); return stack; }
void *FM_graphics_pool_data(unsigned int bytes) { (void)bytes; return 0; }
int FM_graphics_pool_contains(const void *block) { (void)block; return 0; }

int x70_menu_post(void (*callback)(void))
{
    assert(posted_count < sizeof posted / sizeof posted[0]);
    posted[posted_count++] = callback;
    return 0;
}

static void run_posted(void)
{
    while (posted_count) {
        void (*callback)(void) = posted[0];
        memmove(posted, posted + 1, --posted_count * sizeof posted[0]);
        callback();
    }
}

int xpp_gl_session_create(struct xpp_gl_session *session, unsigned int width, unsigned int height)
{
    session->width = width;
    session->height = height;
    session->context = 1;
    return 0;
}
int xpp_gl_session_destroy(struct xpp_gl_session *session) { (void)session; return 0; }
int xpp_gl_session_run(struct xpp_gl_session *session, xpp_gl_session_callback callback, void *context)
{
    (void)session;
    const int result = callback(context);
    assert(!gpu_busy);                                   /* whatever a frame ended with */
    return result;
}
int xpp_gl_session_color_backing(struct xpp_gl_session *session, struct xpp_gl_backing *backing)
{
    (void)session;
    memset(backing, 0, sizeof *backing);
    return 0;
}
int xpp_gl_backing_copy_stock_opaque(const struct xpp_gl_backing *backing, unsigned int x,
    unsigned int y, unsigned int width, unsigned int height,
    unsigned int *dst, unsigned int dst_stride_words)
{
    (void)backing; (void)x; (void)y; (void)width; (void)height; (void)dst; (void)dst_stride_words;
    return 0;
}
int xpp_gl_backing_copy_rgba(const struct xpp_gl_backing *backing, unsigned int x,
    unsigned int y, unsigned int width, unsigned int height,
    unsigned char *dst, unsigned int dst_stride)
{
    (void)backing; (void)x; (void)y; (void)width; (void)height; (void)dst; (void)dst_stride;
    return 0;
}

int xpp_osd_publish_begin_stock_opaque(unsigned int **out) { *out = words; return 0; }
int xpp_osd_publish_begin(unsigned char **rgba) { (void)rgba; return XPP_OSD_PUBLISH_MODE; }
int xpp_osd_publish_cancel(void) { return 0; }
int xpp_osd_publish_commit(void) { ++published; return 0; }
unsigned int xpp_osd_publish_published_sequence(void) { return published; }
unsigned int xpp_osd_publish_acknowledged_sequence(void) { return acknowledged; }
int xpp_osd_publish_request_redraw(void) { ++redraw_requests; return 0; }
void xpp_osd_publish_set_active(unsigned int active) { (void)active; }
void xpp_osd_publish_set_output_observer(xpp_osd_publish_output_observer observer) { (void)observer; }
void xpp_osd_publish_note_damage_rows(int top, int bottom) { (void)top; (void)bottom; }
void xpp_osd_publish_note_damage_all(void) {}
void xpp_osd_publish_note_damage_rect(int left, int top, int right, int bottom)
{
    (void)left; (void)top; (void)right; (void)bottom;
}
void xpp_osd_publish_commit_frame(unsigned int sequence) { (void)sequence; }
static unsigned int scanout_renders, rendered_before, overdue, gl_error;
static int scanout_ready = 1, scanout_copies = 1;
int xpp_osd_publish_scanout_render(void) {
    ++scanout_renders;
    rendered_before = published;
    if (scanout_copies) gles_finish();
    return scanout_copies;
}
int xpp_osd_publish_scanout_ready(void) { return scanout_ready; }
int xpp_osd_publish_scanout_report_overdue(void) { return overdue ? overdue = 0, 1 : 0; }
unsigned int gles_get_current_error(void) { return gl_error; }

static void draw(void *context, unsigned int now_ms) { (void)context; (void)now_ms; gpu_busy = 1; }
static int prepare_draw(void *context, struct FM_GLDamage *damage)
{
    (void)context;
    if (empty_damage) *damage = (struct FM_GLDamage){0};
    return 0;
}
static void presented(void *context) { (void)context; ++presented_calls; }
static void after_present(void *context) { (void)context; ++after_present_calls; }
static void frame_event(void *context, enum FM_GLFrameEvent event)
{
    (void)context;
    if (event == FM_GL_EMPTY_FRAME) ++empty_events;
    if (event == FM_GL_OUTPUT_BOUNDARY) ++boundary_events;
}

/* Stock copied the latest published frame and showed it: its output pass ends. */
static void output_pass(void)
{
    acknowledged = published;
    FM_publisher_output(0u, published, 0u, 0u);
    run_posted();
}

int main(void)
{
    const struct FM_GLView view = {
        .draw = draw, .prepare_draw = prepare_draw, .presented = presented,
        .after_present = after_present, .frame_event = frame_event,
    };
    const struct FM_GLContextConfig config = {0};
    unsigned int redraws;

    /* The opening frame is published and acknowledged at its output pass. */
    assert(FM_GLDisplay_open(&display, &view, &config, 0, 0) == 0);
    run_posted();
    assert(published == 1u && FM_ack_sequence == 1u);
    output_pass();
    assert(presented_calls == 1u && after_present_calls == 1u && FM_ack_sequence == 0u);

    /* A frame that changes nothing is on screen already: acknowledged at once, nothing
     * published, and a redraw requested so an output boundary follows. */
    empty_damage = 1;
    redraws = redraw_requests;
    FM_GLDisplay_requestFrame(&display);
    run_posted();
    assert(empty_events == 1u && published == 1u);
    assert(presented_calls == 2u);
    assert(redraw_requests == redraws + 1u);
    assert(after_present_calls == 1u);

    /* The boundary delivers its after_present, once. */
    output_pass();
    assert(boundary_events == 2u && after_present_calls == 2u);
    output_pass();
    assert(after_present_calls == 2u);

    /* A hidden session presents nothing. */
    FM_GLDisplay_hide(&display);
    FM_GLDisplay_requestFrame(&display);
    run_posted();
    assert(empty_events == 2u && presented_calls == 2u);
    output_pass();
    assert(after_present_calls == 2u);

    /* Closing without hiding first clears a pending acknowledgment so a
     * reopened session does not defer frames behind the closed one. */
    FM_GLDisplay_close(&display);
    empty_damage = 0;
    assert(FM_GLDisplay_open(&display, &view, &config, 0, 0) == 0);
    run_posted();
    assert(FM_ack_sequence == 1u);
    FM_GLDisplay_close(&display);
    assert(FM_ack_sequence == 0u);
    assert(scanout_renders == 0u);

    /* A body with frame buffers of its own: the scanout gets every drawn frame once, before it is
     * published, and neither an unchanged nor a hidden one. */
    scanout_frames = 1;
    published = 0; /* as the publisher does when a page closes */
    assert(FM_GLDisplay_open(&display, &view, &config, 0, 0) == 0);
    run_posted();
    assert(scanout_renders == 1u && rendered_before == published - 1u);
    output_pass();
    empty_damage = 1;
    FM_GLDisplay_requestFrame(&display);
    run_posted();
    assert(scanout_renders == 1u);
    output_pass();
    /* One wait for the GPU when the scanout takes the frame at once; and never none. */
    for (unsigned int i = 0; i < 8u; ++i) {
        const unsigned int waits = gpu_waits;
        scanout_ready = i & 1u;
        scanout_copies = i >> 1 & 1u;
        empty_damage = i >> 2 & 1u;
        FM_GLDisplay_requestFrame(&display);
        run_posted();
        assert(gpu_waits == waits + (!scanout_ready && scanout_copies && !empty_damage ? 2u : 1u));
        output_pass();
    }
    scanout_ready = scanout_copies = 1;
    scanout_renders = 1;
    empty_damage = 1;
    /* A refresh report that did not come is replaced by a stock pass, asked for once. */
    overdue = 1;
    redraws = redraw_requests;
    FM_GLDisplay_requestFrame(&display);
    assert(redraw_requests == redraws + 1u);
    run_posted();
    output_pass();
    empty_damage = 0;
    FM_GLDisplay_hide(&display);
    FM_GLDisplay_requestFrame(&display);
    run_posted();
    assert(scanout_renders == 1u);
    FM_GLDisplay_close(&display);
    /* The renderer's own GL error is still the session's: the scanout does not see the frame. */
    gl_error = 0x0502u;
    published = 0;
    assert(FM_GLDisplay_open(&display, &view, &config, 0, 0) == 0);
    run_posted();
    assert(scanout_renders == 1u && FM_GLDisplay_state(&display) == FM_GL_FAILED);
    return 0;
}
