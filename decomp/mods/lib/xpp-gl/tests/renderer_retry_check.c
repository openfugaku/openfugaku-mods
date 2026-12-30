#include <assert.h>
#include "../window.h"
/* Geometry of the scanout fixture. */
#define XPP_GL_LCD_WIDTH 720u
#define XPP_GL_LCD_HEIGHT 480u
#define XPP_GL_BACKING_WIDTH 1024u
#define XPP_GL_BACKING_HEIGHT 512u
#define XPP_GL_COPY_TILE_ROWS 8u
#define XPP_UI_MODE_PLAY 4u
#define XPP_GL_EGL_SEMAPHORE 0x3bu
#define XPP_GL_EVF_LOGICAL_HEIGHT 540u
#define XPP_GL_EVF_PAGE_WIDTH 1024u
#define XPP_GL_EVF_PAGE_HEIGHT 768u
#define XPP_GL_EVF_BAND_HEIGHT (XPP_GL_EVF_PAGE_HEIGHT / 2u)
#define XPP_GL_EVF_BAND_VIEWPORT_Y 0u
#define XPP_GL_EVF_BAND_VIEWPORT_HEIGHT XPP_GL_EVF_BAND_HEIGHT
#include "../gl.c"

static FM_XppVglibJob *posted[4];
static unsigned int posted_count, prepare_calls, draw_calls, finish_calls;
static unsigned int empty_events, gpu_done_events, export_done_events;
static unsigned int publish_commits, redraw_requests, presented_calls;
static unsigned int acknowledged_sequence;
static unsigned int on_vglib, egl_locked, egl_busy;
static unsigned int close_during_output;
static int refuse_timer;
static void (*timer_callback)(void);
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*callback)(void))
{
    (void)timer;
    assert(id == X70_TIMER_ONESHOT && ms);
    if (refuse_timer) return -1;
    timer_callback = callback;
    return 0;
}
int x70_timer_stop(struct x70_timer *timer) { (void)timer; timer_callback = 0; return 0; }
static unsigned int draw_out_of_memory, panel_calls, failed_calls;
static void count_failed(void *context) { (void)context; ++failed_calls; }
static void count_panel(void *context) { (void)context; ++panel_calls; }
static unsigned int page_percent = 100u;
static int evf_repaint_requested;
static unsigned int front, queued, copy_calls, fail_copy;
static unsigned int copy_destinations[3];
static int window_active;
#if XPP_GL_EVF_DOUBLE_BUFFER
static unsigned int test_panel, reserved_bytes, lease_limit, lease_releases;
static int retiring, window_busy;
#endif
#if XPP_GL_EVF_DOUBLE_BUFFER && !XPP_GL_HARDWARE_MENU_OPACITY
static unsigned int cache_phase, cache_address, cache_bytes, cached_bands;
#endif
static unsigned char staging[XPP_OSD_PUBLISH_FRAME_BYTES];
static struct FM_GLDisplay display;

static int prepare(void *context, struct FM_GLDamage *damage)
{
    (void)context;
    (void)damage;
    return prepare_calls++ == 0u ? 1 : 0;
}
static void draw(void *context, unsigned int now_ms)
{
    (void)context;
    (void)now_ms;
    ++draw_calls;
}
static void finish_draw(void *context) { (void)context; ++finish_calls; }
static void presented(void *context) { (void)context; ++presented_calls; }
static void frame_event(void *context, enum FM_GLFrameEvent event)
{
    (void)context;
    if (event == FM_GL_EMPTY_FRAME) ++empty_events;
    if (event == FM_GL_GPU_DONE) ++gpu_done_events;
    if (event == FM_GL_EXPORT_DONE) ++export_done_events;
    if (event == FM_GL_OUTPUT_BOUNDARY && close_during_output)
        FM_GLDisplay_close(&display);
}

int FM_XppVglib_post(FM_XppVglibJob *callback)
{
    if (posted_count && posted[posted_count - 1u] == callback) return 0;
    assert(posted_count < sizeof posted / sizeof posted[0]);
    posted[posted_count++] = callback;
    return 0;
}
void FM_Tasks_callOnStack(void *stack_top, void (*function)(void *), void *context)
{
    (void)stack_top;
    function(context);
}
int graphics_semaphore_take(unsigned int semaphore, int wait)
{
    assert(on_vglib && semaphore == FM_EGL_SEMAPHORE && wait == 0);
    if (egl_busy) return -50;
    assert(!egl_locked);
    egl_locked = 1;
    return 0;
}
int vglib_egl_unlock(void)
{
    assert(on_vglib && egl_locked);
    egl_locked = 0;
    return 0;
}
int xpp_gl_session_run(struct xpp_gl_session *session,
                       xpp_gl_session_callback callback, void *context)
{
    (void)session;
    return callback(context);
}
int xpp_gl_session_create(struct xpp_gl_session *session, unsigned int width,
                          unsigned int height)
{
    session->width = width;
    session->height = height;
    return 0;
}
static int destroy_failures, destroy_calls;
int xpp_gl_session_destroy(struct xpp_gl_session *session)
{
    (void)session;
    ++destroy_calls;
    return destroy_failures && destroy_failures-- ? XPP_GL_SESSION_EGL : 0;
}
int xpp_gl_session_color_backing(struct xpp_gl_session *session,
                                 struct xpp_gl_backing *backing)
{
    if (draw_out_of_memory) {
        session->gl_error = 0x505u;
        return XPP_GL_SESSION_GL;
    }
    backing->cpu = staging;
    backing->width = FM_BACKING_WIDTH;
    backing->height = FM_BACKING_HEIGHT;
    backing->bpp = 4u;
    return 0;
}
int xpp_gl_backing_copy_rgba(const struct xpp_gl_backing *backing,
                             unsigned int x, unsigned int y,
                             unsigned int width, unsigned int height,
                             unsigned char *destination, unsigned int stride)
{
    (void)backing;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    (void)destination;
    (void)stride;
    return 0;
}
int xpp_osd_publish_begin(unsigned char **rgba)
{
    *rgba = staging;
    return XPP_OSD_PUBLISH_OK;
}
int xpp_osd_publish_commit(void) { return ++publish_commits, XPP_OSD_PUBLISH_OK; }
int xpp_osd_publish_cancel(void) { return XPP_OSD_PUBLISH_OK; }
int xpp_osd_publish_request_redraw(void) { ++redraw_requests; return XPP_OSD_PUBLISH_OK; }
void xpp_osd_publish_set_active(unsigned int active) { (void)active; }
int FM_XppOsd_retire(void) { return XPP_OSD_PUBLISH_OK; }
unsigned int xpp_osd_publish_published_sequence(void) { return publish_commits; }
unsigned int xpp_osd_publish_copied_sequence(void) { return 0; }
unsigned int xpp_osd_publish_acknowledged_sequence(void) { return acknowledged_sequence; }
int FM_xpp_window_available(void) { return window_active; }
unsigned int FM_xpp_window_panel(void)
{
#if XPP_GL_EVF_DOUBLE_BUFFER
    return test_panel;
#else
    return FM_XPP_PANEL_LCD;
#endif
}
int FM_xpp_window_settling(void) { return 0; }
static unsigned int window_reason = FM_XPP_WINDOW_EXTENT;
unsigned int FM_xpp_window_unavailable_reason(struct FM_XppWindowRegisters *seen)
{
    if (seen) *seen = (struct FM_XppWindowRegisters){.flags = 1u, .extent = 0x2cf01dfu};
    return window_reason;
}
int FM_xpp_window_export_ready(void) { return window_active && queued == front; }
void FM_xpp_window_set_boundary(FM_XppWindowBoundary boundary) { (void)boundary; }
int FM_xpp_window_queue(unsigned int address, int opaque, unsigned int panel,
                        unsigned int percent)
{
    (void)opaque;
    (void)percent;
    assert(window_active && panel == FM_XPP_PANEL_EVF);
#if XPP_GL_EVF_DOUBLE_BUFFER && !XPP_GL_HARDWARE_MENU_OPACITY
    if (address == FM_scanout_back && percent < 100u)
        assert(cache_phase == 0u && cached_bands == copy_calls);
#endif
    queued = address;
    return 1;
}
void FM_xpp_window_hide(void) { }
unsigned int FM_xpp_window_front(void) { return front; }
static unsigned int native_asked, native_repeated;
int FM_xpp_window_request_native(int again)
{
    ++native_asked;
    native_repeated += again != 0;
    return 1;
}
int FM_xpp_window_quiet(void)
{
#if XPP_GL_EVF_DOUBLE_BUFFER
    return !window_busy;
#else
    return 1;
#endif
}
void *FM_XppGraphics_reservePage(unsigned int bytes, unsigned int alignment)
{
#if XPP_GL_EVF_DOUBLE_BUFFER
    assert(on_vglib && lease_limit && !reserved_bytes && alignment == 64u);
    if (bytes > lease_limit) return 0;
    reserved_bytes = bytes;
    return staging;
#else
    (void)bytes;
    (void)alignment;
    assert(0);
    return 0;
#endif
}
int FM_XppGraphics_releaseScanout(void *storage, unsigned int epoch)
{
#if XPP_GL_EVF_DOUBLE_BUFFER
    assert(on_vglib && storage == staging && epoch == 1u && retiring && !window_busy);
    assert(reserved_bytes);
    reserved_bytes = 0;
    ++lease_releases;
    return 0;
#else
    (void)epoch;
    (void)storage;
    assert(0);
    return -1;
#endif
}
int FM_xpp_export_band(const struct xpp_gl_session *session,
    const struct xpp_gl_backing *backing, unsigned int destination,
    unsigned int destination_bytes, unsigned int view_height, unsigned int top, unsigned int bottom)
{
    (void)session;
    (void)backing;
    (void)destination_bytes;
    assert(window_active && copy_calls < 3u);
    assert(top < bottom && bottom <= view_height);
    copy_destinations[copy_calls++] = destination;
#if XPP_GL_EVF_DOUBLE_BUFFER && !XPP_GL_HARDWARE_MENU_OPACITY
    if (FM_page_percent < 100u && destination >= FM_scanout_back &&
        destination - FM_scanout_back < FM_EVF_BYTES && copy_calls != fail_copy) {
        assert(cache_phase == 0u);
        cache_address = destination + top * FM_EVF_ROW_BYTES;
        cache_bytes = (bottom - top) * FM_EVF_ROW_BYTES;
        cache_phase = 1u;
    }
#endif
    return copy_calls == fail_copy ? XPP_GL_SESSION_COPY : 0;
}
void FM_xpp_resolve_alpha(const struct xpp_gl_backing *backing, unsigned int view_height,
    unsigned int left, unsigned int top, unsigned int right, unsigned int bottom)
{
    (void)backing;
    (void)view_height;
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
    assert(0);
}
void xpp_osd_publish_set_output_observer(xpp_osd_publish_output_observer observer)
{
    (void)observer;
}
/* Overlay opacity: the test sets the page percentage, and the
 * stock plane stay stock-opaque (window.c owns the real percentage). */
unsigned int FM_xpp_page_percent(void) { return page_percent; }
void FM_xpp_alpha_scale(unsigned int address, unsigned int words, unsigned int percent)
{
#if XPP_GL_EVF_DOUBLE_BUFFER && !XPP_GL_HARDWARE_MENU_OPACITY
    assert(cache_phase == 2u && address == cache_address &&
           words * 4u == cache_bytes && percent == 75u);
    cache_phase = 3u;
#else
    (void)address;
    (void)words;
    (void)percent;
    assert(0);
#endif
}
static int clock_ms = 1;
int dispatch_get_milliseconds(int *milliseconds) { *milliseconds = clock_ms; return 0; }
int dispatch_delay_request(int request) { (void)request; return 0; }
/* Keep the same stock pool for this test. */
void FM_XppGraphics_poolWasReset(void) { }
unsigned int FM_XppGraphics_poolEpoch(void) { return 1; }
int dispatch_current_task(void) { return 1; }
volatile unsigned char ui_mode = 3;
int FM_xpp_window_mode_allows_lease(unsigned int mode) { return mode == 3u; }
#if XPP_GL_EVF_DOUBLE_BUFFER
void FM_xpp_window_stop_exports(void) { retiring = 1; }
int FM_xpp_window_retiring(void) { return retiring; }
static unsigned int retire_calls;
void FM_xpp_window_retire(void) { assert(retiring); ++retire_calls; }
void FM_xpp_window_released(void) { retiring = 0; }
#else
void FM_xpp_window_stop_exports(void) { assert(0); }
int FM_xpp_window_retiring(void) { return 0; }
void FM_xpp_window_retire(void) { assert(0); }
void FM_xpp_window_released(void) { assert(0); }
#endif
void FM_xpp_window_playback_departure(void) { assert(0); }
void FM_xpp_window_playback_return(void) { assert(0); }
int FM_xpp_window_playback_pending(void) { return 0; }
void gles_finish(void) {}
#if XPP_GL_EVF_DOUBLE_BUFFER
int FM_xpp_scanout_boot_ready(void) { return 1; }
unsigned int FM_xpp_scanout_claim_back(void)
{
    assert(on_vglib && (reserved_bytes || FM_panel == FM_XPP_PANEL_EVF) && !retiring && !window_busy);
    return 0x04d02000u;
}
int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags)
{
    (void)flags;
#if !XPP_GL_HARDWARE_MENU_OPACITY
    if (kind == FM_CACHES_INVALIDATE) {
        assert(cache_phase == 1u && (uintptr_t)storage == cache_address && bytes == cache_bytes);
        cache_phase = 2u;
    } else {
        assert(kind == FM_CACHES_CLEAN);
        assert(cache_phase == 3u && (uintptr_t)storage == cache_address && bytes == cache_bytes);
        cache_phase = 0u;
        ++cached_bands;
    }
#else
    (void)storage;
    (void)bytes;
    (void)kind;
    assert(0);
#endif
    return 1;
}
void gles_bind_texture(unsigned int target, unsigned int name)
{ (void)target; (void)name; assert(0); }
void gles_tex_image2d(unsigned int target, int level, unsigned int internal,
    int width, int height, int border, unsigned int format, unsigned int type, const void *pixels)
{
    (void)target; (void)level; (void)internal; (void)width; (void)height;
    (void)border; (void)format; (void)type; (void)pixels; assert(0);
}
void gles_framebuffer_texture2d(unsigned int target, unsigned int attachment,
    unsigned int textarget, unsigned int texture, int level)
{ (void)target; (void)attachment; (void)textarget; (void)texture; (void)level; assert(0); }
unsigned int gles_check_framebuffer_status(unsigned int target)
{ (void)target; assert(0); return 0; }
unsigned int gles_get_current_error(void) { assert(0); return 0; }
#endif

static int run_posted(void)
{
    FM_XppVglibJob *callback;
    assert(posted_count != 0u);
    callback = posted[0];
    --posted_count;
    if (posted_count) posted[0] = posted[1];
    on_vglib = 1;
    int retry = callback();
    on_vglib = 0;
    assert(!egl_locked);
    return retry;
}

static void configure_evf(void *context, unsigned int bands, unsigned int rows,
                          unsigned int alignment, int repaint)
{
    (void)context;
    assert(bands == FM_EVF_BANDS && rows && alignment);
    evf_repaint_requested = repaint;
}

static int no_band_damage(void *context, unsigned int band, unsigned int viewport_y,
                          struct FM_GLBandDamage *damage)
{
    (void)context;
    (void)band;
    (void)viewport_y;
    (void)damage;
    assert(0);
    return 0;
}

static void no_bands_queued(void *context) { (void)context; assert(0); }

static void check_evf_opacity_change(void)
{
    FM_panel = FM_XPP_PANEL_EVF;
    FM_scanout_lease = staging;
    FM_view = (struct FM_GLView){
        .configure_bands = configure_evf,
        .draw_band = no_band_damage,
        .bands_queued = no_bands_queued,
        .prepare_draw = prepare,
    };
    for (unsigned int percent = 50u; percent <= 100u; percent += 50u) {
        FM_export_pending = 0;
        FM_evf_repaint = 0;
        prepare_calls = 0; /* The first attempt waits for renderer resources. */
        page_percent = percent;
        struct FM_RenderCall call = {0};
        assert(FM_render_context(&call) == 0);
        assert(FM_export_pending);
        assert(evf_repaint_requested == !XPP_GL_HARDWARE_MENU_OPACITY);
        assert(FM_evf_repaint == !XPP_GL_HARDWARE_MENU_OPACITY);
    }
}

#if XPP_GL_EVF_DOUBLE_BUFFER
static struct FM_GLBandRows changed[FM_EVF_BANDS];

static int replay_band(void *context, unsigned int band, unsigned int viewport_y,
                       struct FM_GLBandDamage *damage)
{
    (void)context;
    assert(viewport_y == 0);
    damage->changed = changed[band];
    damage->drawn = damage->missed;
    FM_band_miss(&damage->drawn, damage->changed);
    return damage->drawn.bottom != 0;
}

static void bands_queued(void *context)
{
    (void)context;
    memset(changed, 0, sizeof changed);
}

static void check_evf_back_buffer(void)
{
    FM_scanout_lease = (void *)(uintptr_t)0x04200000u;
    const unsigned int first = FM_scanout_pixels();
    const unsigned int second = FM_scanout_back = 0x04d02000u;
    const unsigned int band_bytes = FM_EVF_BAND_HEIGHT * FM_EVF_ROW_BYTES;
    FM_view = (struct FM_GLView){.draw_band = replay_band, .bands_queued = bands_queued};
    FM_hidden = 0;
    FM_want_visible = 1;
    FM_export_pending = 1;
    window_active = 1;
    for (unsigned int band = 0; band < FM_EVF_BANDS; ++band) {
        FM_evf_missed[0][band].bottom = FM_EVF_BAND_HEIGHT;
        FM_evf_missed[1][band].bottom = FM_EVF_BAND_HEIGHT;
    }
    struct FM_RenderCall call = {0};
    struct FM_GLDamage damage = {.opaque = 1};
    assert(FM_export_evf(&call, &damage) == 0 && queued == first && copy_calls == 3);
    assert(copy_destinations[0] == first && copy_destinations[2] == first + 2u * band_bytes);
    FM_export_pending = 1;
    assert(FM_export_evf(&call, &damage) == 0 && copy_calls == 3 && front == 0);

    front = queued;
    copy_calls = 0;
    changed[0] = (struct FM_GLBandRows){8, 24};
    FM_page_percent = 75u;
    assert(FM_export_evf(&call, &damage) == 0 && queued == second && copy_calls == 3);
    FM_page_percent = 100u;
    assert(copy_destinations[0] == second && copy_destinations[2] == second + 2u * band_bytes);
    assert(FM_evf_missed[0][0].top == 8 && FM_evf_missed[0][0].bottom == 24);
    assert(FM_evf_missed[0][1].bottom == 0);

    front = queued;
    copy_calls = 0;
    fail_copy = 2;
    FM_export_pending = 1;
    changed[2] = (struct FM_GLBandRows){48, 64};
    assert(FM_export_evf(&call, &damage) == XPP_GL_SESSION_COPY && copy_calls == 2);
    assert(queued == second && front == second && changed[2].bottom == 64);
    assert(copy_destinations[0] == first && copy_destinations[1] == first + 2u * band_bytes);
    copy_calls = 0;
    fail_copy = 0;
    assert(FM_export_evf(&call, &damage) == 0 && queued == first && copy_calls == 2);
    assert(FM_evf_missed[0][0].bottom == 0 && FM_evf_missed[1][2].bottom == 64);
}

/* Stock may never draw its shooting screen after a page closed. The release
 * asks again after each second and then gives the window back without it. */
static void check_unanswered_release(void)
{
    const int start = clock_ms = 5000;
    window_busy = 1;
    retiring = 0;
    FM_window_release_pending = 1;
    FM_release_since_ms = (unsigned int)start;
    FM_release_asked = 0;
    native_asked = native_repeated = retire_calls = 0;
    xpp_gl_release_forced_record = 0;
    for (clock_ms = start + 100; clock_ms < start + 1000; clock_ms += 100) FM_nudge_release();
    assert(native_asked == 9u && native_repeated == 0u && !retiring);
    for (; clock_ms < start + 3000; clock_ms += 100) FM_nudge_release();
    assert(native_repeated == 2u && !retiring && !xpp_gl_release_forced_record);
    for (; clock_ms < start + 4000; clock_ms += 100) FM_nudge_release();
    assert(retiring && retire_calls == 10u && native_asked == 29u);
    assert(xpp_gl_release_forced_record == 1u);
    /* Once the display has left the page's buffer nothing more is asked. */
    window_busy = 0;
    FM_nudge_release();
    assert(retire_calls == 10u);
    FM_window_release_pending = 0;
    retiring = 0;
    clock_ms = 1;
}

static void check_panel_lease_capacity(void)
{
    FM_scanout_lease = 0;
    FM_view = (struct FM_GLView){0};
    FM_set_state(FM_GL_RUNNING);
    FM_hidden = 1;
    FM_last_panel = FM_panel = test_panel = FM_XPP_PANEL_LCD;
    FM_session.height = FM_BACKING_HEIGHT;
    window_reason = 0;
    /* A fragmented pool can fit the LCD page but cannot fit the EVF page. */
    lease_limit = 2681600u;
    egl_busy = 1;
    assert(!FM_GLDisplay_show(&display));
    assert(run_posted() == 1);
    assert(!FM_hidden && reserved_bytes == FM_SCANOUT_BYTES + FM_PLAYBACK_BLANK_BYTES);

    window_busy = 1;
    test_panel = FM_XPP_PANEL_EVF;
    FM_window_output(0);
    assert(run_posted() == 0);
    assert(retiring && FM_hidden && FM_window_release_pending && lease_releases == 0);
    assert(reserved_bytes == FM_SCANOUT_BYTES + FM_PLAYBACK_BLANK_BYTES);

    /* A stock boundary releases the LCD lease. The larger allocation can
     * then fail and retry while the page remains hidden. */
    window_busy = 0;
    FM_session.height = FM_EVF_BAND_HEIGHT;
    FM_window_output(0);
    /* Without a timer nothing else is sure to bring the next try, so the job is
     * "busy" and stock's next request reruns it. A later try can still arm it. */
    timer_callback = 0;
    refuse_timer = 1;
    assert(run_posted() == 1 && !timer_callback && !posted_count);
    assert(FM_hidden && !reserved_bytes && FM_XppGL_waitingForGraphics());
    refuse_timer = 0;
    FM_window_output(0);
    /* The job is not "busy": a still menu makes no stock request to end that.
     * Nothing but the timer brings the next try. */
    timer_callback = 0;
    assert(run_posted() == 0 && posted_count == 0u && timer_callback);
    assert(lease_releases == 1 && !retiring && FM_hidden && !reserved_bytes);
    assert(FM_XppGL_waitingForGraphics());
    lease_limit = FM_EVF_BYTES + FM_PLAYBACK_BLANK_BYTES;
    timer_callback();
    assert(posted_count == 1u);
    assert(run_posted() == 1);
    assert(!FM_hidden && FM_scanout_fits_evf && reserved_bytes == lease_limit);

    /* Back on the LCD the larger lease goes back first: while it is held the
     * pool may have no room for the taller LCD backing. The page is hidden
     * until the display has left the old buffer, then takes an LCD lease. */
    window_busy = 1;
    test_panel = FM_XPP_PANEL_LCD;
    FM_window_output(0);
    assert(run_posted() == 0);
    assert(retiring && FM_hidden && FM_window_release_pending && lease_releases == 1);
    assert(reserved_bytes == lease_limit);
    window_busy = 0;
    FM_session.height = FM_BACKING_HEIGHT;
    FM_window_output(0);
    assert(run_posted() == 1);
    assert(!FM_hidden && !FM_scanout_fits_evf && lease_releases == 2);
    assert(reserved_bytes == FM_SCANOUT_BYTES + FM_PLAYBACK_BLANK_BYTES);

    /* Persistent EVF pool fragmentation: after 4 consecutive EVF lease
     * failures, fall back to single-buffered EVF on FM_scanout_back rather
     * than leaving stock's screen up forever, and release cleanly on return
     * to LCD without releasing a graphics-pool lease. */
    lease_limit = FM_SCANOUT_BYTES + FM_PLAYBACK_BLANK_BYTES;
    window_busy = 1;
    test_panel = FM_XPP_PANEL_EVF;
    FM_window_output(0);
    assert(run_posted() == 0);
    window_busy = 0;
    FM_session.height = FM_EVF_BAND_HEIGHT;
    for (unsigned int attempt = 0; attempt < 3u; ++attempt) {
        if (attempt) timer_callback();
        else FM_window_output(0);
        assert(run_posted() == 0 && posted_count == 0u);
        assert(FM_hidden && !FM_scanout_single_evf && !reserved_bytes);
    }
    timer_callback();
    assert(run_posted() == 1);
    assert(!FM_hidden && FM_scanout_fits_evf && FM_scanout_single_evf && !reserved_bytes);
    assert(FM_stats.buffers == 1u && FM_scanout_pixels() == 0x04d02000u);
    assert(FM_XppGL_scanoutBlank() == 0u || FM_XppGL_scanoutBlank() == (unsigned int)(uintptr_t)FM_evf_single_blank);
    /* Return to LCD: retires single-buffered EVF without releasing pool lease,
     * then takes a normal LCD double-buffered lease. */
    window_busy = 1;
    test_panel = FM_XPP_PANEL_LCD;
    FM_window_output(0);
    assert(run_posted() == 0);
    window_busy = 0;
    FM_session.height = FM_BACKING_HEIGHT;
    FM_window_output(0);
    assert(run_posted() == 1);
    assert(!FM_hidden && !FM_scanout_fits_evf && !FM_scanout_single_evf);
    assert(lease_releases == 3 && reserved_bytes == FM_SCANOUT_BYTES + FM_PLAYBACK_BLANK_BYTES);
}
#endif

int main(void)
{
    const struct FM_GLView view = {
        .draw = draw,
        .presented = presented,
        .prepare_draw = prepare,
        .finish_draw = finish_draw,
        .frame_event = frame_event,
    };

    display.session_state = FM_GL_RUNNING;
    display.gl_visible = 1;
    FM_active_display = &display;
    FM_state = FM_GL_RUNNING;
    FM_hidden = 0;
    FM_want_visible = 1;
    FM_view = view;

    /* The UI publishes a frame request without entering EGL. A busy
     * stock owner defers that frame without spinning on VGLIB. */
    egl_busy = 1;
    FM_GLDisplay_requestFrame(&display);
    assert(posted_count == 1u && prepare_calls == 0u);
    assert(run_posted() == 1);
    assert(posted_count == 0u && prepare_calls == 0u && FM_requested);
    egl_busy = 0;

    FM_GLDisplay_requestFrame(&display);
    assert(posted_count == 1u);
    run_posted();

    /* A renderer refusal is not an empty frame and does not await stock output. */
    assert(prepare_calls == 1u);
    assert(FM_deferred == 0u);
    assert(draw_calls == 0u);
    assert(empty_events == 0u);
    assert(publish_commits == 0u);
    assert(presented_calls == 0u);
    assert(posted_count == 0u);

    /* An explicit renderer request queues a fresh pass without an output event. */
    FM_GLDisplay_requestFrame(&display);
    assert(posted_count == 1u);
    run_posted();
    assert(prepare_calls == 2u);
    assert(draw_calls == 1u);
    assert(finish_calls == 1u);
    assert(empty_events == 0u);
    assert(gpu_done_events == 1u);
    assert(export_done_events == 1u);
    assert(publish_commits == 1u);
    assert(redraw_requests == 1u);
    assert(presented_calls == 0u);

    /* A visible request waits for the copied frame's output acknowledgement. */
    FM_GLDisplay_requestFrame(&display);
    assert(posted_count == 1u);
    run_posted();
    assert(prepare_calls == 2u);
    assert(draw_calls == 1u);
    assert(publish_commits == 1u);
    assert(FM_ack_sequence == 1u);
    assert(FM_deferred == 1u);
    assert(FM_requested == 1u);
    assert(posted_count == 0u);

    /* The output callback reports the publisher's acknowledged sequence and
     * releases the retained request. */
    acknowledged_sequence = 1u;
    FM_publisher_output(0u, 1u, 1u, 1u);
    assert(posted_count == 1u);
    run_posted();
    assert(presented_calls == 1u);
    assert(FM_ack_sequence == 2u);
    assert(FM_deferred == 0u);
    assert(prepare_calls == 3u);
    assert(draw_calls == 2u);
    assert(publish_commits == 2u);

    /* Hidden warm rendering draws without taking an OSD staging lease. */
    FM_GLDisplay_hide(&display);
    FM_GLDisplay_requestFrame(&display);
    assert(posted_count == 1u);
    run_posted();
    assert(prepare_calls == 4u);
    assert(draw_calls == 3u);
    assert(publish_commits == 2u);
    assert(FM_ack_sequence == 0u);

    /* A frame the graphics pool has no memory for is drawn again: the view
     * returns its textures once per try, and the wait record asks for room. */
    FM_view.panel_changed = count_panel;
    draw_out_of_memory = 1;
    FM_GLDisplay_requestFrame(&display);
    /* The job is not "busy": that waits for stock's next request, which a still menu never
     * makes. Nothing but the timer brings the next try. */
    assert(run_posted() == 0 && posted_count == 0u && timer_callback);
    assert(FM_state == FM_GL_RUNNING && FM_requested && !FM_backing_rendered);
    assert(xpp_gl_artwork_wait_record == 1u && xpp_gl_memory_retries_record == 1u);
    /* A request from elsewhere does not hurry the next try. */
    FM_GLDisplay_requestFrame(&display);
    assert(run_posted() == 0 && xpp_gl_memory_retries_record == 1u && panel_calls == 0u);
    timer_callback();
    egl_busy = 1;
    assert(run_posted() == 1 && panel_calls == 0u); /* the reset waits for EGL */
    egl_busy = 0;
    draw_out_of_memory = 0;
    FM_GLDisplay_requestFrame(&display);
    assert(run_posted() == 0);
    assert(panel_calls == 1u && FM_backing_rendered && FM_state == FM_GL_RUNNING);
    assert(xpp_gl_artwork_wait_record == 0u && FM_memory_since_ms == 0u);
    /* A shortage that lasts fails the display, and the view hears of it at
     * once: no timer, wait or request stays behind. */
    FM_view.display_failed = count_failed;
    draw_out_of_memory = 1;
    FM_GLDisplay_requestFrame(&display);
    FM_memory_since_ms = FM_now_ms() - FM_MEMORY_WAIT_MS;
    if (!FM_memory_since_ms) --FM_memory_since_ms;
    assert(run_posted() == 0 && FM_state == FM_GL_FAILED && FM_stats.gl_error == 0x505u);
    assert(failed_calls == 1u && !FM_memory_timer_on);
    assert(!xpp_gl_artwork_wait_record && !FM_memory_since_ms && !FM_memory_reset);
    draw_out_of_memory = 0;
    FM_state = FM_GL_RUNNING;
    FM_view.panel_changed = 0;
    FM_view.display_failed = 0;

    /* REC never shows through the OSD publisher: without an LCD window lease
     * the page stays hidden, stock keeps its scene, and the job retries. */
    posted_count = 0u;
    FM_GLDisplay_show(&display);
    assert(posted_count == 1u);
    assert(run_posted() == 1);
    assert(FM_hidden && !display.gl_visible && !FM_scanout_lease);
    assert(xpp_gl_lease_failures_record == 1u);
    assert(xpp_gl_lease_reason_record == FM_XPP_WINDOW_EXTENT);
    assert(xpp_gl_lease_registers_record.extent == 0x2cf01dfu);
    assert(!FM_XppGL_onScreen());

    /* Model a close posted after the job has decided whether to hide. Its
     * queued wake must process the entire closing transition. */
    close_during_output = 1;
    /* Two refusals of the session's destruction do not keep it closing. */
    destroy_failures = 2;
    destroy_calls = 0;
    FM_publisher_output(0u, 2u, 2u, 2u);
    assert(run_posted() == 0);
    assert(FM_GLDisplay_state(&display) == FM_GL_CLOSING);
    assert(posted_count == 1u);
    assert(run_posted() == 0);
    assert(FM_GLDisplay_state(&display) == FM_GL_CLOSED);
    assert(FM_GLDisplay_released(&display));
    assert(destroy_calls == 2 && !destroy_failures && xpp_gl_close_errors_record == 1u);
    check_evf_opacity_change();
#if XPP_GL_EVF_DOUBLE_BUFFER
    check_evf_back_buffer();
    check_unanswered_release();
    check_panel_lease_capacity();
#endif
    return 0;
}
