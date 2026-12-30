#ifndef X70_COMPOSITOR_H
#define X70_COMPOSITOR_H

#define X70_COMPOSITOR_LAYERS 4   /* graphics group 1, stock's OSD group */
enum x70_compositor_state {
    X70_COMPOSITOR_CLOSED, X70_COMPOSITOR_OPENING,
    X70_COMPOSITOR_ACTIVE, X70_COMPOSITOR_CLOSING
};
/* Native image-commit IRQ context, at most once per kind-0 pacing event.
 * Wrapping guest milliseconds, same clock as touch. No waits, rendering,
 * allocation or stock UI calls in this callback. */
typedef void (*x70_compositor_frame)(unsigned int milliseconds, void *context);

/* One session on the image engine that drives the current output (the
 * rear LCD, or HDMI while stock or hdmi-rec outputs there), owning both of
 * its graphics groups. Width/height bound its viewport within that engine's
 * canvas. Open/close complete through the stock plane-commit callback; poll
 * state(). Open is task-only, with no VGLIB lock held: it can wait for an
 * in-flight stock render before returning. Resident timing clients already
 * own their GPU resources and take display ownership without that wait.
 * Returns 1 while stock fills the output with one color: open again later. */
int x70_compositor_open(unsigned int width, unsigned int height,
                        x70_compositor_frame frame, void *context);
/* Engine of the open (or last) session: 1 LCD, 0 HDMI. */
unsigned int x70_compositor_engine(void);
/* Read the output's currently enabled OSD window sources, rather than a
 * stock buffer index that can already name an in-flight next frame. */
int x70_compositor_scanout_uses(const void *pixels);
void x70_compositor_close(void);
/* Stock stopped the output for a standby. No commit comes to finish a close,
 * so the windows and the timing subscription go back here, and the session is
 * CLOSED. Task context, after stock stopped the engine. */
void x70_compositor_output_stopped(void);
/* Stock copies a stopped engine's marks to the other output with its next
 * display update. Without this, marks stock has not hidden yet show there in the
 * old output's place. Stock shows them again once it has drawn. */
void x70_compositor_clear_stock_marks(int engine);
/* Stock redraws the whole screen by itself at the end of an output change: a
 * close meanwhile posts no redraw. One would have stock draw the new output's
 * layout into the old output's surface. */
void x70_compositor_withhold_redraw(int withheld);
/* Stock's render draws with its current layout, which during an output change
 * can still be the old output's. While withheld, render requests are kept and
 * the last one is sent when the withholding ends. */
void x70_compositor_withhold_render(int withheld);
/* Defer stock GPU work during a producer's return to an owned screen. The
 * display and completion waiters still run; clear before handing stock a
 * screen again. Task context, with no GPU work or wait. */
void x70_compositor_hold_stock(int held);
/* Withhold stock OSD publications to the output engine for at most limit_ms, so
 * the display keeps the graphics it showed when the hold began. Stock keeps its
 * processing state and publishes the newest state when the hold ends. The hold
 * ends at x70_compositor_release_stock_output (the GL layer's first output,
 * and close), or at the limit. Task context; arm before stock draws its menu. */
void x70_compositor_hold_stock_output(unsigned int limit_ms);
void x70_compositor_release_stock_output(void);
/* Keep stock's OSD (graphics group 1's windows) and marks (the focus frame)
 * off the output engine for at most limit_ms, while stock publishes the rest
 * of its output, live view included. Stock's saved state is left unchanged.
 * Ends with x70_compositor_release_stock_output or at the limit. A screen-on
 * client hides stock's first frames until its own first output. Any context. */
void x70_compositor_hide_stock_osd(unsigned int limit_ms);
/* While the output shows no stock OSD (stock's last publication there showed
 * none, as in a capture's blackout), keep it off until a layer shows;
 * otherwise nothing. The limit runs again from stock's first publication that
 * shows its OSD, so it bounds only how late the owner's first frame comes
 * after stock's icons are due. An owner about to take the output over calls
 * this before stock can publish its OSD, so the panel goes from no OSD to the
 * owner's, whichever of stock's publication and the open comes first. Open
 * calls it too. Any context. */
void x70_compositor_keep_stock_osd_off(unsigned int limit_ms);
/* Startup and a foreground session may cover the focus frame at the same
 * time. Stock's marks return at the next commit once both have released. */
enum x70_stock_marks_owner {
    X70_STOCK_MARKS_HUD,
    X70_STOCK_MARKS_SESSION,
    X70_STOCK_MARKS_OWNERS
};
void x70_compositor_withhold_stock_marks(enum x70_stock_marks_owner owner, int withheld);
/* Resident clients keep the native output subscription while CLOSED. This
 * arms timing before the first takeover; the closed callback is inert.
 * Release after the final close to allow unloading. Task context. */
int x70_compositor_retain_timing(void);
void x70_compositor_release_timing(void);
/* Poll from task context until CLOSED: its first observation acknowledges
 * close by posting the deferred stock OSD redraw once. Interrupt-context
 * queries only read state; they leave subscription removal and redraw for
 * the next task poll. Call state() to finish closing before unloading code. */
enum x70_compositor_state x70_compositor_state(void);

/* Leave the windows of both graphics groups to the frame callback, which
 * programs them through the stock display setters: layers are not
 * published. For register probes. Only while CLOSED (returns -1 otherwise);
 * applies to the next session and clears when it closes. Restoration at
 * close is unchanged. */
int x70_compositor_manual_windows(void);

/* Caller-owned, uncached 32-bit storage, bytes A,B,G,R (word 0xRRGGBBAA,
 * straight alpha in the low byte; camera, 2026-10-20), e.g. X70_SHARED. Pitch is BYTES,
 * divisible by four, <=16384; width <= pitch/4, height <=32767. Storage
 * must remain alive until CLOSED, including a close requested by frame().
 * Slots ascend bottom to top: graphics group 1 windows 3..0 (on the camera a
 * lower window covers a higher one).
 * Initially hidden. Configure while CLOSED or from frame(); serialize
 * external callers. Layers survive close/reopen. No copying/allocation.
 * While no layer shows, an open session leaves stock's windows (and the
 * overlays' slots) as stock last published them: the panel keeps stock's
 * display until the owner shows a layer. A session opened while stock showed
 * no OSD keeps stock's OSD off until then (x70_compositor_keep_stock_osd_off,
 * bounded): the owner's first frame is the first OSD the panel shows. */
int x70_compositor_layer_create(void *buffer, unsigned int pitch,
                                unsigned int width, unsigned int height);
int x70_compositor_layer_destroy(int layer);
struct x70_compositor_view {
    int x, y, source_x, source_y;
    unsigned int width, height;
    unsigned int alpha, visible; /* 0..128 (128 full), 0/1 */
};
/* Coordinates in -32768..32767, viewport dimensions 1..8192. Clipping
 * intersects source bounds and the session's screen, adjusting both the
 * source address and destination. A fully clipped layer is disabled. */
int x70_compositor_layer_set(int layer, const struct x70_compositor_view *view);
/* Point a layer at other storage of the same pitch and size (a tile
 * swap). Same rules as layer_set. */
int x70_compositor_layer_contents(int layer, void *buffer);

/* Overlays: windows above the session owner's layers, for a client that
 * does not run the frame callback (a picture shown over the owner's screen).
 * Overlay k uses group 1 window k (0 is the top), only while no layer of the
 * owner occupies that window; it shows only while a session is ACTIVE.
 * Show or move from any task: the next staged frame applies it, never a
 * half-written one. Serialize callers of one overlay. Pixels use the layer
 * format (uncached, straight alpha, pitch in bytes divisible by four); x and y
 * are on the session's screen. Keep pixels alive after hide until
 * x70_compositor_scanout_uses(pixels) is 0. */
#define X70_COMPOSITOR_OVERLAYS 3
int x70_compositor_overlay_show(unsigned int overlay, const void *pixels, unsigned int pitch,
                                int x, int y, unsigned int width, unsigned int height,
                                unsigned int alpha);
int x70_compositor_overlay_hide(unsigned int overlay);

/* Stock OSD rendering without presentation. While a capture is set, each
 * stock frame render draws into stock's undisplayed buffer and calls
 * capture(pixels, pitch, width, height, context) in the VGLIB task, then
 * retires its waiters; nothing is flipped or published. The displayed stock
 * buffer stays intact, in either compositor state. Pass 0 to restore normal
 * renders. Renders that change output source are dropped, not captured.
 * The callback must copy what it needs before returning. Task context. */
typedef void (*x70_compositor_capture)(const unsigned int *pixels, unsigned int pitch,
                                       unsigned int width, unsigned int height, void *context);
void x70_compositor_capture_stock(x70_compositor_capture capture, void *context);
/* Exclusive rendering. While the session is OPENING or ACTIVE, each frame-render
 * request runs render(context) in the VGLIB task in place of the
 * suppressed stock render, after stock's waiters retire. The VGLIB lock is
 * not held: take vglib_lock() around GPU work, and wait outside it.
 * Stock's EGL binding must be current again on return. Pass 0 to remove.
 * Task context. */
typedef void (*x70_compositor_render)(void *context);
void x70_compositor_render_exclusive(x70_compositor_render render, void *context);
/* Post one frame-render request straight to the VGLIB task, without a
 * stock UI pass. Any task, including render() itself. 0, or -1 when the
 * queue refuses. */
int x70_compositor_request_render(void);
/* One bounded VGLIB job, independent of display ownership. Used to retire
 * GPU resources after close has already returned the output to stock.
 * Its request renders no stock frame.
 * One pending job; the same job may be posted again while pending. */
int x70_compositor_post_render(x70_compositor_render job, void *context);
/* Stock's linear OSD buffer 0 or 1 for the current output source
 * (uncached, pitch width*4, the layer format) and its EGL native pixmap,
 * a target for eglCopyBuffers. Only while stock rendering is suppressed
 * or captured. 0 when the source has no buffers. */
unsigned int *x70_compositor_stock_buffer(unsigned int index, void **native_pixmap,
                                          unsigned int *width, unsigned int *height);
/* Called in the VGLIB task before each presented stock render (closed
 * session, no capture) with the frame still on screen. Copy what is needed
 * before returning. Pass 0 to remove. Task context. */
void x70_compositor_observe_stock(x70_compositor_capture observe, void *context);
/* The stock buffer currently displayed (uncached), for use as a layer
 * while the stock render is suppressed or captured. For special live-view
 * and video sources, returns the active OSD window from the output shadow.
 * Width/height/pitch out. */
unsigned int *x70_compositor_stock_frame(unsigned int *width, unsigned int *height,
                                         unsigned int *pitch);

/* Observe an output commit after its register stores and completion
 * callbacks. The processing argument is its value at entry, or 1 when the
 * compositor applied its own frame: either way the engine took a complete
 * register image. IRQ context;
 * no waits, allocation or rendering. Up to four observers, registered at
 * boot in notification order. Duplicate registration is idempotent.
 * Returns 0, -22 for null, or -28 when full. */
typedef void (*x70_compositor_commit)(unsigned int engine,unsigned int processing);
int x70_compositor_observe_commit(x70_compositor_commit observer);
/* Register one boot-time preparer for normal stock output commits. It runs
 * after retained windows have been staged and immediately before stock
 * applies the saved state, but only while processing==1. Arguments are the
 * engine and the stock window in the staged graphics group (0 without
 * passive windows, 3 when the stock surface was moved below them). Runs in
 * IRQ context: keep it bounded and do not wait, allocate, render, call stock
 * UI code, or access MMIO. The same callback may register again; another
 * owner is refused. */
typedef void (*x70_compositor_stock_prepare)(unsigned int engine,
                                             unsigned int stock_window);
int x70_compositor_register_stock_prepare(x70_compositor_stock_prepare callback);
/* IRQ-safe notification after a completed stock output commit. The callback
 * records a pending request; the compositor owner copies the graphics state. */
void x70_compositor_note_stock_commit(unsigned int engine);
/* Boot-time subscriptions after a normal stock render has completed its
 * display wait and released the VGLIB lock. Task context; resource retirement
 * is allowed. Job requests that present no stock frame, and exclusive or
 * offscreen renders, do not notify these observers. */
int x70_compositor_observe_frame_complete(void (*observer)(void));
/* Stock's frame is on the panel: a stock render was presented since the
 * layer last rendered. A closed layer's last image stays until then. */
int x70_compositor_stock_shown(void);
/* Stock is updating its display's scene (EXR II overlay 48's display update),
 * or has finished: frames the compositor presents wait for the end. */
void x70_compositor_stock_scene(int updating);
/* Includes both output shadows and graphics saved by an exclusive session. */
int x70_compositor_bitmap_in_use(const void *pixels,unsigned int bytes);

/* Passive windows on a stock OSD presentation. VGLIB task only, under its
 * lock, after stock configures group 1 window 0 and before publication.
 * Stock is moved to window 3; up to three caller-owned bitmaps occupy 2..0.
 * Retained windows are reapplied before each stock display commit.
 * count=0 disables prior passive windows. Exclusive sessions refuse it.
 * Pixels/pitch use the same uncached straight-alpha layout as layer_create. */
struct x70_compositor_bitmap {
    const void *pixels;
    unsigned int pitch;
    int x,y;
    unsigned int width,height;
};
/* Optional diagnostic window, below no caller-owned overlay. Invoked
 * only when a passive window is available. */
typedef int (*FM_ScreenTile)(unsigned engine, struct x70_compositor_bitmap *out);
void FM_Screen_registerTile(FM_ScreenTile provider);
int x70_compositor_present_bitmaps(unsigned int engine,
    const struct x70_compositor_bitmap *bitmaps,unsigned int count);

#endif
