#include "x70mod.h"
#include "api.h"
#include "../include/x70_compositor.h"
#include "../include/fm_screen_picture.h"
#pragma weak FM_Screen_publishOutput
#include "drivers/display/display_input_state.h"
#include "drivers/display/output_configuration_state.h"
#include "graphics/openvg/vglib/render_state.h"
#include "gen/screen_exr2_target.generated.h"
#include "compositor_engines.h"
#include "stock_present.h"

/* The uncached view of DRAM, [UNCACHED, UNCACHED_END); the display reads physical
 * addresses, the offset into that view. */
#define DRAM_BYTES 0x20000000U
#define UNCACHED SCREEN_EXR2_UNCACHED_ALIAS
#define UNCACHED_END (UNCACHED + DRAM_BYTES)
#define PHYSICAL(address) ((address) & (UNCACHED - 1))
_Static_assert(UNCACHED >= DRAM_BYTES && !(UNCACHED & (UNCACHED - 1)),
               "compositor: the target's uncached_alias must be a DRAM-sized power-of-two window");

extern const struct RenderTransition vglib_parameter_transitions[];
extern volatile unsigned int kernel0_interrupt_nesting, kernel1_interrupt_nesting;
/* render_transition.c types (file-local in decomp). */
struct RenderSurfaceDimensions {
    unsigned short width, height;
    unsigned int buffers[2];
    void *allocation;
};
extern const struct RenderSurfaceDimensions render_surface_dimensions[6];
/* Stock brackets every frame render with channel 0x13, level 8/0. */
extern int output_route_set_requested_level(unsigned int channel,
                                            unsigned int level, int option);
struct Layer {
    unsigned int buffer, pitch, width, height;
    struct x70_compositor_view view;
};
/* These are fields of the stock packed register image (display_saved_apply),
 * not MMIO addresses. Save only graphics: live video remains stock-owned. */
struct GraphicsSnapshot {
    unsigned char groups[0x98], header[4];
    unsigned int positions[2][4], flags;
};
static X70_SHARED struct {
    volatile enum x70_compositor_state phase;
    volatile unsigned int redraw_pending;
    unsigned int retained_timing;
    int timing_handle;
    unsigned int engine, width, height, in_frame, owns_graphics;
    unsigned int stock_snapshot_valid;
    volatile unsigned int stock_snapshot_engine;
    volatile unsigned int stock_snapshot_pending;
    x70_compositor_frame frame;
    void *context;
    x70_compositor_capture capture, observe;
    void *capture_context, *observe_context;
    struct Layer layers[X70_COMPOSITOR_LAYERS];
    struct GraphicsSnapshot stock;
    volatile unsigned int manual_windows;
    volatile unsigned int hold_stock;
    volatile unsigned int redraw_withheld;
    volatile unsigned int render_withheld, render_owed;
    x70_compositor_render render;
    void *render_context;
    x70_compositor_render job;
    void *job_context;
} compositor;

/* Overlay requests: the client writes between two increments of sequence;
 * stage() copies a request only when sequence is even and unchanged, and
 * otherwise keeps the request it staged last. */
struct Overlay {
    unsigned int buffer, pitch, width, height, alpha, visible;
    int x, y;
};
static X70_SHARED struct {
    volatile unsigned int sequence;
    struct Overlay request;
} overlay_requests[X70_COMPOSITOR_OVERLAYS];
static X70_SHARED struct Overlay overlays_staged[X70_COMPOSITOR_OVERLAYS];

void x70_compositor_frame_boundary(void);
/* The output clock arms one frame. Plane changes use the existing stock
 * image-engine commit callback, whose event depends on the output mode. */
static X70_SHARED volatile unsigned int frame_due;
void x70_compositor_publish_graphics(unsigned int engine);
static void save_graphics(unsigned int engine);
static void restore_graphics(void);
static void configure_group(unsigned int engine);
static int consume_stock_snapshot(unsigned int engine);
/* One slot per x70_compositor_observe_frame_complete caller that can share an image: the FUJIMOD footer,
 * BUG REPORT, the Focal runtime, Focalized UI's session and the camera-test boot-frame-stamps (five), with room
 * for more. A full table refuses the next caller, and Focalized UI refused never starts its session.
 * tests/test_frame_observers.py checks the callers against FRAME_OBSERVERS. */
#define FRAME_OBSERVERS 8u
X70_SHARED static void (*frame_observers[FRAME_OBSERVERS])(void);
static volatile int stock_shown;
/* Set while stock's display update runs. It draws into its next buffer, then
 * configures that buffer and toggles its count of the shown one. Windows
 * saved in between no longer match stock: the closed layer gives the panel
 * back on the buffer stock draws next, or on windows the update then
 * enabled, and the display shows a half-drawn frame or no graphics until
 * stock's next update (X-E2S: the histogram blank for up to 100 ms after a
 * half-press). An opening layer takes the display, and saves stock's windows,
 * only between stock's updates. */
static X70_SHARED volatile unsigned int stock_updating;
/* Which of stock's buffers the panel went back to stock on when a layer
 * closed, until stock's next frame (-1: the one stock counts as shown). */
static X70_SHARED volatile int handed_buffer = -1;
/* Stock's scene updates (x70_compositor_stock_scene) and the frame presented
 * after one (stock_present.h). A render during an update draws the scene
 * half-updated: X-E2S, the histogram plot missing. update_owed: a
 * presentation drew the other buffer and owes the update that draws stock's
 * counted one again. */
static X70_SHARED struct StockPresent stock_present;
static X70_SHARED volatile unsigned int update_owed;
static int send_present(void);
int x70_compositor_observe_frame_complete(void (*observer)(void))
{
    unsigned int i;
    if(!observer)return -22;
    for(i=0;i<FRAME_OBSERVERS;i++){
        if(frame_observers[i]==observer)return 0;
        if(!frame_observers[i]){frame_observers[i]=observer;return 0;}
    }
    return -28;
}
int x70_compositor_bitmap_in_use(const void *pixels,unsigned int bytes)
{
    unsigned int engine,window,address=PHYSICAL((unsigned int)pixels);
    if(compositor.phase!=X70_COMPOSITOR_CLOSED||compositor.owns_graphics||compositor.capture)return 1;
    for(engine=0;engine<2;engine++){
        const unsigned char *saved=(const void *)&display_saved_bank.contexts[engine];
        unsigned int mask=*(const unsigned int *)(saved+0xa0);
        for(window=0;window<4;window++){
            unsigned int source=PHYSICAL(*(const unsigned int *)(saved+0xb0+window*16));
            if((mask&(1u<<(window*4)))&&source-address<bytes)return 1;
        }
    }
    return 0;
}

static void barrier(void) { __asm__ volatile("dmb sy" ::: "memory"); }
/* Stock output hold: while held, stock's OSD publications to the output engine
 * are withheld, so the display keeps the graphics it showed when the hold
 * began. Stock's processing state stays pending until the hold ends. */
static X70_SHARED volatile unsigned int stock_output_held;
static X70_SHARED volatile int stock_output_started, stock_output_limit_ms;
static int mutable(void)
{
    return compositor.phase == X70_COMPOSITOR_CLOSED || compositor.in_frame;
}
static int task_context(void)
{
    unsigned int mode, core;
    __asm__ volatile("mrs %0,cpsr" : "=r"(mode));
    mode &= 31;
    if (mode != 0x10 && mode != 0x13 && mode != 0x1f) return 0;
    __asm__ volatile("mrc p14,0,%0,c2,c0,0" : "=r"(core));
    if (core == 0x4003) return kernel0_interrupt_nesting == 0;
    if (core == 0x5003) return kernel1_interrupt_nesting == 0;
    return 0;
}
enum x70_compositor_state x70_compositor_state(void)
{
    enum x70_compositor_state phase = compositor.phase;
    barrier();
    /* A session closed before any timing callback acquired the graphics
     * (for example an output whose timing event never arrives) owns nothing
     * to restore: removing its subscription completes the close. A callback
     * already running on the other CPU still restores what it saved. */
    if (phase == X70_COMPOSITOR_CLOSING && !compositor.owns_graphics &&
        compositor.timing_handle && !compositor.retained_timing && task_context() &&
        display_cancel_scheduled_request(compositor.timing_handle) == 0) {
        compositor.timing_handle = 0;
        barrier();
        if (!compositor.owns_graphics &&
            __sync_bool_compare_and_swap(&compositor.phase, X70_COMPOSITOR_CLOSING, X70_COMPOSITOR_CLOSED)) {
            compositor.stock_snapshot_valid = 0;
            phase = X70_COMPOSITOR_CLOSED;
        } else
            phase = compositor.phase;
    }
    /* Unsubscribe outside the dispatcher's queue iteration. A CLOSED
     * callback is inert until task acknowledgment reclaims its slot. */
    if (phase == X70_COMPOSITOR_CLOSED && compositor.timing_handle &&
        !compositor.retained_timing && task_context()) {
        if (display_cancel_scheduled_request(compositor.timing_handle) != 0)
            return X70_COMPOSITOR_CLOSING;
        compositor.timing_handle = 0;
    }
    /* Task-side close acknowledgment; IRQ queries remain observational.
     * Claim before posting so repeated/reentrant polls cannot send twice.
     * Stock's frames while the layer was up were not shown, and the redraw
     * does not always request one again (X-E2S: a REC list opened as the
     * layer closed stayed off the panel; X70: the layer's last frame stayed
     * after MF SNAP FOCUS closed): present stock's frame as it is. */
    if (phase == X70_COMPOSITOR_CLOSED && compositor.redraw_pending && task_context() &&
        __sync_bool_compare_and_swap(&compositor.redraw_pending, 1, 0) &&
        !compositor.redraw_withheld) {
        playback_post_event_41e9(2);
        if (!stock_shown) (void)send_present();
    }
    return phase;
}
void x70_compositor_withhold_redraw(int withheld)
{
    compositor.redraw_withheld = withheld != 0;
    barrier();
}
/* The image engine that drives the display output: the timing configuration
 * word that display_schedule_request (0x95fab0) uses to pick the LCD (1:
 * engine 1, 0xfff6e000) or HDMI (0: engine 0, 0xfff6b000) timing events.
 * Returns -1 for any other configuration. */
static int output_engine(void)
{
    int configuration = display_engine1_configuration_word();
    return configuration == 1 ? 1 : configuration == 0 ? 0 : -1;
}
int x70_compositor_scanout_uses(const void *pixels)
{
    int engine = output_engine();
    unsigned int window, address = PHYSICAL((unsigned int)pixels);
    volatile const unsigned int *registers;
    if (engine < 0 || !address) return 0;
    registers = COMPOSITOR_ENGINE_REGISTERS(engine);
    for (window = 0; window < 4; ++window)
        if ((registers[0x90 / 4] & (1u << (window * 4))) &&
            PHYSICAL(registers[0xb4 / 4 + window]) == address) return 1;
    return 0;
}

unsigned int x70_compositor_engine(void) { return compositor.engine; }
int x70_compositor_manual_windows(void)
{
    if (compositor.phase != X70_COMPOSITOR_CLOSED) return -1;
    compositor.manual_windows = 1;
    barrier();
    return 0;
}
int x70_compositor_retain_timing(void)
{
    struct DisplayTaskRequest request = {{x70_compositor_frame_boundary}, 1, 2, 0};
    if (!task_context() || output_engine() < 0) return -1;
    compositor.retained_timing = 1;
    if (!compositor.timing_handle &&
        (display_schedule_request(&request, &compositor.timing_handle) ||
         !compositor.timing_handle)) {
        compositor.retained_timing = 0;
        x70_compositor_state();
        return -1;
    }
    return 0;
}

void x70_compositor_release_timing(void)
{
    compositor.retained_timing = 0;
    x70_compositor_state();
}

/* Group 1's window enables (display_set_range_enabled: saved halfword
 * 0x54 + group * 0x4c). */
#define GROUP1_ENABLES 0xa0
/* An owner opening while stock shows no OSD keeps it that way until the
 * owner's first frame: the panel goes from no OSD straight to the owner's.
 * Stock would otherwise draw its own icons in between (X-E2S, after a shot:
 * live view returns from the capture's blackout, stock's REC icons show about
 * 70 ms later and the owner's about 70 ms after that). The limit only bounds
 * a late first frame; an earlier hide, such as a screen-on client's, keeps
 * its own. */
#define OPEN_OSD_OFF_LIMIT_MS 500u
static X70_SHARED volatile unsigned int stock_osd_hidden;
/* Whether the engine's last publication showed stock's OSD. Stock's saved
 * state runs ahead of the panel: after a shot it enables its window about
 * 30 ms before it publishes it (X-E2S emulator). */
static X70_SHARED volatile unsigned int stock_osd_published[2];
int display_read_group_mask(int engine, int group, unsigned int *mask);
static void note_published(unsigned int engine, int stock_windows)
{
    unsigned int enables = 0;
    if (stock_windows) display_read_group_mask((int)engine, 1, &enables);
    stock_osd_published[engine] = (enables & 0x1111) != 0;
}
/* Set by x70_compositor_keep_stock_osd_off: the limit restarts at the first
 * publication in which stock shows its OSD, so it bounds the owner's first
 * frame after stock's own icons are due, however long the blackout lasts. */
static X70_SHARED volatile unsigned int stock_osd_until_due;
void x70_compositor_keep_stock_osd_off(unsigned int limit_ms)
{
    const int engine = output_engine();
    if (engine < 0 || stock_osd_hidden || stock_osd_published[engine]) return;
    x70_compositor_hide_stock_osd(limit_ms);
    stock_osd_until_due = 1;
    barrier();
}
int x70_compositor_open(unsigned int width, unsigned int height,
                        x70_compositor_frame frame, void *context)
{
    struct DisplayTaskRequest request = {{x70_compositor_frame_boundary}, 1, 2, 0};
    int engine = output_engine(), result;
    unsigned int output_width, output_height;
    if (compositor.phase != X70_COMPOSITOR_CLOSED || engine < 0) return -1;
    /* Stock tracks the active output dimensions as presets and engine modes
     * change. Bound the retained canvas by that selected output, not by a
     * model-specific panel or HDMI maximum. */
    if (!width || !height ||
        display_read_output_dimensions(engine, &output_width, &output_height) != 0 ||
        !output_width || !output_height || width > output_width || height > output_height)
        return -1;
    if (!display_runtime_bank.contexts[engine].initialized || !task_context()) return -1;
    /* Stock fills the new output with one color for about 100 ms of an
     * output change (X-E2S eye sensor, emulator). */
    if (display_context_selection.alternate_source) return 1;
    /* A caller may reopen directly rather than polling the completed close. */
    if (x70_compositor_state() != X70_COMPOSITOR_CLOSED) return -1;
    /* Resident clients have already prepared their resources. Ownership
     * cannot wait for stock's mutex, which includes display completion.
     * A new client still drains stock before initializing its GPU surfaces. */
    if (!compositor.retained_timing) vglib_lock();
    if (compositor.phase != X70_COMPOSITOR_CLOSED) {
        if (!compositor.retained_timing) vglib_unlock();
        return -1;
    }
    /* Run before the priority-1 stock image callback when that output uses
     * kind 0 (HDMI class 2); LCD class 1 applies at kind 2 instead.
     * reserved=1 is persistent, flags=0 selects status bit1 SET. Stock
     * owns IRQ0x37 registration/multiplexing, including other subscribers.
     * Its registrar can fail after inserting an entry: cancel that entry
     * before returning failure, retaining its handle for task-side retry. */
    result = compositor.timing_handle ? 0 :
        display_schedule_request(&request, &compositor.timing_handle);
    if (result != 0 || !compositor.timing_handle) {
        if (compositor.timing_handle &&
            display_cancel_scheduled_request(compositor.timing_handle) == 0)
            compositor.timing_handle = 0;
        if (!compositor.retained_timing) vglib_unlock();
        return -1;
    }
    frame_due = 0;
    compositor.width = width;
    compositor.height = height;
    compositor.frame = frame;
    compositor.context = context;
    configure_group((unsigned int)engine);
    /* The output observer only posts a pending snapshot request. Copying is
     * done by the compositor owner, never while waiting on an IRQ-side lock. */
    if (!consume_stock_snapshot((unsigned int)engine) &&
        (!compositor.stock_snapshot_valid ||
         compositor.stock_snapshot_engine != (unsigned int)engine)) {
        save_graphics((unsigned int)engine);
    }
    compositor.stock_snapshot_engine = (unsigned int)engine;
    compositor.stock_snapshot_valid = 1;
    compositor.engine = (unsigned int)engine;
    if (FM_Screen_publishOutput)
        FM_Screen_publishOutput(compositor.engine, compositor.engine, 0);
    barrier();
    handed_buffer = -1;
    x70_compositor_keep_stock_osd_off(OPEN_OSD_OFF_LIMIT_MS);
    compositor.phase = X70_COMPOSITOR_OPENING;
    if (!compositor.retained_timing) vglib_unlock();
    return 0;
}
void x70_compositor_hold_stock(int held)
{
    compositor.hold_stock = held != 0;
    barrier();
}

void x70_compositor_hold_stock_output(unsigned int limit_ms)
{
    int ticks;
    if (!limit_ms) return;
    dispatch_get_ticks(&ticks);
    stock_output_started = ticks;
    stock_output_limit_ms = (int)limit_ms;
    barrier();
    stock_output_held = 1;
    barrier();
}

static X70_SHARED unsigned int stock_marks_hidden[2];
static X70_SHARED int stock_osd_started, stock_osd_limit_ms;
void x70_compositor_hide_stock_osd(unsigned int limit_ms)
{
    int ticks;
    if (!limit_ms) return;
    dispatch_get_ticks(&ticks);
    stock_osd_started = ticks;
    stock_osd_limit_ms = (int)limit_ms;
    stock_osd_until_due = 0;
    barrier();
    stock_osd_hidden = 1;
    barrier();
}

void x70_compositor_release_stock_output(void)
{
    stock_output_held = 0;
    stock_osd_hidden = 0;
    barrier();
}

static int stock_osd_withheld(unsigned int engine)
{
    if (!stock_osd_hidden || (int)engine != output_engine()) return 0;
    unsigned int enables = 0;
    if (stock_osd_until_due && !display_read_group_mask((int)engine, 1, &enables) &&
        (enables & 0x1111)) {
        int ticks;
        dispatch_get_ticks(&ticks);
        stock_osd_started = ticks;
        stock_osd_until_due = 0;
        barrier();
    }
    if (dispatch_elapsed_milliseconds(stock_osd_started) >= stock_osd_limit_ms) {
        stock_osd_hidden = 0;
        barrier();
        return 0;
    }
    return 1;
}

/* Group 1's window enables, masked for this publication only. The commit
 * callback runs between stock's own setters, so stock's value is restored
 * as it was. Register 0x108 is the focus frame (apply_stock_marks). */
static void apply_saved_without_osd(unsigned int engine)
{
    unsigned short *enables =
        (void *)((unsigned char *)&display_saved_bank.contexts[engine] + GROUP1_ENABLES);
    const unsigned short stock = *enables;
    *enables = stock & 0xeeee;
    display_apply_saved_state(engine);
    *enables = stock;
    COMPOSITOR_ENGINE_REGISTERS(engine)[0x108 / 4] = 0;
    stock_marks_hidden[engine] = 1;
}

/* Withholding is bounded: a hold that outlives its limit ends at the next
 * stock publication, so stock is never frozen. */
static int stock_output_withheld(unsigned int engine)
{
    if (!stock_output_held || (int)engine != output_engine()) return 0;
    if (dispatch_elapsed_milliseconds(stock_output_started) >= stock_output_limit_ms) {
        stock_output_held = 0;
        barrier();
        return 0;
    }
    return 1;
}

/* Stock draws some shooting-display marks, such as the focus frame, with the
 * image engine's rectangle overlay instead of its OSD: register 0x108 enables
 * them, written from the saved image's word 0xe8 by display_apply_saved_state
 * (stock's draw cache reaches them through display_set_selected_item_active).
 * A client covering stock's screen withholds them at each commit. Stock's
 * saved image is left alone; it is written back at the first commit after the
 * withholding ends. */
/* Separate words let each task release its own hold without a shared
 * read-modify-write in the display path. */
static X70_SHARED volatile unsigned int stock_marks_withheld[X70_STOCK_MARKS_OWNERS];
void x70_compositor_withhold_stock_marks(enum x70_stock_marks_owner owner, int withheld)
{
    stock_marks_withheld[owner] = withheld != 0;
    barrier();
}
static void apply_stock_marks(unsigned int engine)
{
    volatile unsigned int *registers = COMPOSITOR_ENGINE_REGISTERS(engine);
    const unsigned int *saved = (const void *)&display_saved_bank.contexts[engine];
    if ((stock_marks_withheld[X70_STOCK_MARKS_HUD] ||
         stock_marks_withheld[X70_STOCK_MARKS_SESSION]) && (int)engine == output_engine()) {
        registers[0x108 / 4] = 0;
        stock_marks_hidden[engine] = 1;
    } else if (stock_marks_hidden[engine]) {
        registers[0x108 / 4] = saved[0xe8 / 4];
        stock_marks_hidden[engine] = 0;
    }
}
void x70_compositor_clear_stock_marks(int engine)
{
    unsigned int *saved = (void *)&display_saved_bank.contexts[engine];
    saved[0xe8 / 4] = 0;
}

void x70_compositor_close(void)
{
    x70_compositor_release_stock_output();
    if (compositor.phase != X70_COMPOSITOR_CLOSED) {
        barrier();
        compositor.phase = X70_COMPOSITOR_CLOSING;
        compositor.manual_windows = 0;
    }
}
void x70_compositor_output_stopped(void)
{
    x70_compositor_release_stock_output();
    if (compositor.phase != X70_COMPOSITOR_CLOSED) {
        if (compositor.owns_graphics) {
            restore_graphics();
            compositor.redraw_pending = 1;
        }
        compositor.owns_graphics = 0;
        compositor.manual_windows = 0;
        compositor.stock_snapshot_valid = 0;
        barrier();
        compositor.phase = X70_COMPOSITOR_CLOSED;
    }
    /* Not x70_compositor_state(): it would post the redraw to an output that
     * is off. The first poll after the restart does. */
    compositor.retained_timing = 0;
    if (compositor.timing_handle &&
        display_cancel_scheduled_request(compositor.timing_handle) == 0)
        compositor.timing_handle = 0;
}
int x70_compositor_layer_create(void *buffer, unsigned int pitch,
                                unsigned int width, unsigned int height)
{
    unsigned int address = (unsigned int)buffer, i;
    if (!mutable() || address < UNCACHED || address >= UNCACHED_END ||
        (address & 3) || !pitch || (pitch & 3) || pitch > 16384 ||
        !width || width > pitch / 4 || !height || height > 32767 ||
        height > (UNCACHED_END - address) / pitch) return -1;
    for (i = 0; i < X70_COMPOSITOR_LAYERS; ++i) {
        struct Layer *layer = &compositor.layers[i];
        if (layer->buffer) continue;
        layer->buffer = address;
        layer->pitch = pitch;
        layer->width = width;
        layer->height = height;
        layer->view.x = layer->view.y = 0;
        layer->view.source_x = layer->view.source_y = 0;
        layer->view.width = width;
        layer->view.height = height > 8192 ? 8192 : height;
        layer->view.alpha = 128;
        layer->view.visible = 0;
        return i;
    }
    return -1;
}
int x70_compositor_layer_destroy(int index)
{
    if (!mutable() || (unsigned int)index >= X70_COMPOSITOR_LAYERS ||
        !compositor.layers[index].buffer) return -1;
    compositor.layers[index].buffer = 0;
    return 0;
}
int x70_compositor_layer_contents(int index, void *buffer)
{
    unsigned int address = (unsigned int)buffer;
    struct Layer *layer = &compositor.layers[(unsigned int)index % X70_COMPOSITOR_LAYERS];
    if (!mutable() || (unsigned int)index >= X70_COMPOSITOR_LAYERS || !layer->buffer ||
        address < UNCACHED || address >= UNCACHED_END || (address & 3) ||
        layer->height > (UNCACHED_END - address) / layer->pitch) return -1;
    layer->buffer = address;
    return 0;
}
static int coordinate(int value) { return value >= -32768 && value <= 32767; }
static void overlay_request(unsigned int overlay, const struct Overlay *request)
{
    __sync_add_and_fetch(&overlay_requests[overlay].sequence, 1);
    barrier();
    overlay_requests[overlay].request = *request;
    barrier();
    __sync_add_and_fetch(&overlay_requests[overlay].sequence, 1);
}
int x70_compositor_overlay_show(unsigned int overlay, const void *pixels, unsigned int pitch,
                                int x, int y, unsigned int width, unsigned int height,
                                unsigned int alpha)
{
    const unsigned int address = (unsigned int)pixels;
    const struct Overlay request = {
        .buffer = address, .pitch = pitch, .width = width, .height = height,
        .alpha = alpha, .visible = 1, .x = x, .y = y,
    };
    if (overlay >= X70_COMPOSITOR_OVERLAYS || address < UNCACHED || address >= UNCACHED_END ||
        (address & 3) || !pitch || (pitch & 3) || pitch > 16384 || !width ||
        width > pitch / 4 || !height || height > 8192 ||
        height > (UNCACHED_END - address) / pitch || alpha > 128 ||
        !coordinate(x) || !coordinate(y)) return -1;
    overlay_request(overlay, &request);
    return 0;
}
int x70_compositor_overlay_hide(unsigned int overlay)
{
    const struct Overlay request = {0};
    if (overlay >= X70_COMPOSITOR_OVERLAYS) return -1;
    overlay_request(overlay, &request);
    return 0;
}
static int clip(int *position, int *source, int size, int bound, int screen);
static void stage_overlays(unsigned int engine)
{
    unsigned int k;
    for (k = 0; k < X70_COMPOSITOR_OVERLAYS; ++k) {
        const unsigned int sequence = overlay_requests[k].sequence;
        struct Overlay *staged = &overlays_staged[k];
        struct DisplayRangePacket range;
        int x, y, sx = 0, sy = 0, width, height;
        barrier();
        if (!(sequence & 1)) {
            const struct Overlay request = overlay_requests[k].request;
            barrier();
            if (overlay_requests[k].sequence == sequence) *staged = request;
        }
        /* The owner's layer in slot (LAYERS - 1 - k) holds window k. */
        if (!staged->visible || !staged->alpha ||
            compositor.layers[X70_COMPOSITOR_LAYERS - 1 - k].buffer) continue;
        x = staged->x; y = staged->y;
        width = clip(&x, &sx, (int)staged->width, (int)staged->width, (int)compositor.width);
        height = clip(&y, &sy, (int)staged->height, (int)staged->height, (int)compositor.height);
        if (width <= 0 || height <= 0) continue;
        range.first = x; range.second = y;
        range.third = width; range.fourth = height;
        range.fifth = staged->pitch / 4;
        range.flag = staged->alpha; range.reserved = 0;
        display_write_range_packet(engine, 1, k, &range);
        display_set_item_configuration(engine, 1, k, staged->buffer + sy * staged->pitch + sx * 4);
        display_set_range_enabled(engine, 1, k, 1);
    }
}
int x70_compositor_layer_set(int index, const struct x70_compositor_view *view)
{
    if (!mutable() || (unsigned int)index >= X70_COMPOSITOR_LAYERS ||
        !compositor.layers[index].buffer || !view || !view->width || !view->height ||
        view->width > 8192 || view->height > 8192 || view->alpha > 128 ||
        view->visible > 1 || !coordinate(view->x) || !coordinate(view->y) ||
        !coordinate(view->source_x) || !coordinate(view->source_y)) return -1;
    compositor.layers[index].view = *view;
    return 0;
}

/* Stock clears group 1's format when the output restarts after a standby and
 * sets it (vglib_configure_display) with its next render, which a session
 * holds back. */
static void configure_group(unsigned int engine)
{
    unsigned char *saved = (void *)&display_saved_bank.contexts[engine];
    if (compositor.manual_windows || (saved[0x9c] & 7)) return;
    saved[0x9c] |= 1;
    saved[3] = (saved[3] & 0xf0) | 11;
}

static void save_graphics(unsigned int engine)
{
    unsigned char *saved = (void *)&display_saved_bank.contexts[engine];
    struct DisplayInputContext *input = &display_input_bank.contexts[engine];
    unsigned int i, g;
    for (i = 0; i < sizeof(compositor.stock.groups); ++i)
        compositor.stock.groups[i] = saved[0x50 + i];
    compositor.stock.header[0] = saved[2];
    compositor.stock.header[1] = saved[3];
    compositor.stock.header[2] = saved[8];
    compositor.stock.header[3] = saved[9];
    compositor.stock.flags = input->flags;
    for (g = 0; g < 2; ++g)
        for (i = 0; i < 4; ++i)
            compositor.stock.positions[g][i] = input->group_values[g][i];
}
static int consume_stock_snapshot(unsigned int engine)
{
    if (!__sync_lock_test_and_set(&compositor.stock_snapshot_pending, 0))
        return 0;
    barrier();
    if (compositor.stock_snapshot_engine != engine) return 0;
    save_graphics(engine);
    barrier();
    compositor.stock_snapshot_engine = engine;
    compositor.stock_snapshot_valid = 1;
    return 1;
}
void x70_compositor_note_stock_commit(unsigned int engine)
{
    if (engine > 1 ||
        (compositor.phase != X70_COMPOSITOR_CLOSED &&
         compositor.phase != X70_COMPOSITOR_OPENING) ||
        compositor.owns_graphics)
        return;
    compositor.stock_snapshot_engine = engine;
    barrier();
    /* The output callback can interrupt a snapshot copy. Leave a pending
     * request for the owner to consume after this callback returns. */
    __sync_lock_test_and_set(&compositor.stock_snapshot_pending, 1);
}
static void restore_graphics(void)
{
    unsigned char *saved = (void *)&display_saved_bank.contexts[compositor.engine];
    struct DisplayInputContext *input = &display_input_bank.contexts[compositor.engine];
    unsigned int i, g;
    for (i = 0; i < sizeof(compositor.stock.groups); ++i)
        saved[0x50 + i] = compositor.stock.groups[i];
    saved[2] = (saved[2] & 15) | (compositor.stock.header[0] & 240);
    saved[3] = (saved[3] & 240) | (compositor.stock.header[1] & 15);
    saved[8] = (saved[8] & 15) | (compositor.stock.header[2] & 240);
    saved[9] = (saved[9] & 240) | (compositor.stock.header[3] & 15);
    input->flags = (input->flags & ~0x3cU) | (compositor.stock.flags & 0x3c);
    for (g = 0; g < 2; ++g)
        for (i = 0; i < 4; ++i)
            input->group_values[g][i] = compositor.stock.positions[g][i];
}
/* Bounds on public coordinates/dimensions keep all arithmetic in signed int. */
static int clip(int *position, int *source, int size, int bound, int screen)
{
    if (*source < 0) { size += *source; *position -= *source; *source = 0; }
    if (*position < 0) { size += *position; *source -= *position; *position = 0; }
    if (size > bound - *source) size = bound - *source;
    if (size > screen - *position) size = screen - *position;
    return size;
}
/* Whether any of the owner's layers shows. Until one does, the panel keeps
 * stock's windows as stock last published them: an owner that took the
 * display before its first frame would otherwise put a buffer it has not
 * drawn on the panel (X-E2S, after a shot: the layer reopened on the stock
 * buffer stock had not redrawn since the capture, and the shooting display
 * went blank until the owner's first frame, about 70 ms). */
static int layers_shown(void)
{
    unsigned int i;
    for (i = 0; i < X70_COMPOSITOR_LAYERS; ++i) {
        const struct Layer *layer = &compositor.layers[i];
        if (layer->buffer && layer->view.visible && layer->view.alpha) return 1;
    }
    return 0;
}

static FM_ScreenTile tile_provider;
void FM_Screen_registerTile(FM_ScreenTile provider) { tile_provider = provider; }

static void stage_bitmap(unsigned int engine, unsigned int window,
                         const struct x70_compositor_bitmap *b)
{
    struct DisplayRangePacket packet;
    packet.first=b->x;packet.second=b->y;packet.third=b->width;packet.fourth=b->height;
    packet.fifth=b->pitch/4;packet.flag=128;packet.reserved=0;
    display_write_range_packet(engine,1,window,&packet);
    display_set_item_configuration(engine,1,window,(unsigned int)b->pixels);
    display_set_range_enabled(engine,1,window,1);
}

static void stage(void)
{
    unsigned int i;
    /* Group 1 keeps stock's own format settings (vglib_configure_display
     * writes format 1, source format 11). On the camera, format 1 with source
     * format 0 showed red, see-through layers (2026-10-19); group 0 has no
     * settable source format and stays stock's. */
    unsigned int engine = compositor.engine;
    display_set_range_enabled(engine, 1, 255, 0);
    for (i = 0; i < X70_COMPOSITOR_LAYERS; ++i) {
        const struct Layer *layer = &compositor.layers[i];
        struct DisplayRangePacket range;
        int x = layer->view.x, y = layer->view.y;
        int sx = layer->view.source_x, sy = layer->view.source_y;
        int width, height;
        if (!layer->buffer || !layer->view.visible || !layer->view.alpha) continue;
        width = clip(&x, &sx, layer->view.width, layer->width, compositor.width);
        height = clip(&y, &sy, layer->view.height, layer->height, compositor.height);
        if (width <= 0 || height <= 0) continue;
        range.first = x; range.second = y;
        range.third = width; range.fourth = height;
        range.fifth = layer->pitch / 4;
        range.flag = layer->view.alpha; range.reserved = 0;
        /* Camera, 2026-10-19: a lower window covers a higher one, so slot 0
         * (bottom) is window 3 and the top slot is window 0. */
        display_write_range_packet(engine, 1, X70_COMPOSITOR_LAYERS - 1 - i, &range);
        display_set_item_configuration(engine, 1, X70_COMPOSITOR_LAYERS - 1 - i,
                                       layer->buffer + sy * layer->pitch + sx * 4);
        display_set_range_enabled(engine, 1, X70_COMPOSITOR_LAYERS - 1 - i, 1);
    }
    stage_overlays(engine);
    /* A warm Focal UI session owns the live-view windows as well. Use
     * window 0 only when its normal layer has no visible content. */
    if (tile_provider && !(overlays_staged[0].visible && overlays_staged[0].alpha)) {
        const struct Layer *top = &compositor.layers[X70_COMPOSITOR_LAYERS-1];
        struct x70_compositor_bitmap tile;
        if ((!top->buffer || !top->view.visible || !top->view.alpha) &&
            tile_provider(engine, &tile))
            stage_bitmap(engine, 0, &tile);
    }
}

void x70_compositor_capture_stock(x70_compositor_capture capture, void *context)
{
    /* The VGLIB task reads both under its lock. */
    vglib_lock();
    compositor.capture = capture;
    compositor.capture_context = context;
    vglib_unlock();
}
void x70_compositor_observe_stock(x70_compositor_capture observe, void *context)
{
    vglib_lock();
    compositor.observe = observe;
    compositor.observe_context = context;
    vglib_unlock();
}
unsigned int *x70_compositor_stock_frame(unsigned int *width, unsigned int *height,
                                         unsigned int *pitch)
{
    int source = render_state.current_source;
    const struct RenderSurfaceDimensions *surface;
    if (source == 8 || source == 10) {
        int engine = output_engine();
        const unsigned char *saved;
        const struct DisplayInputContext *input;
        unsigned int enabled, geometry, address, frame_width, frame_height;
        if (engine < 0) return 0;
        saved = (const unsigned char *)&display_saved_bank.contexts[engine];
        input = &display_input_bank.contexts[engine];
        enabled = *(const unsigned int *)(saved + 0xa0);
        geometry = *(const unsigned int *)(saved + 0xdc);
        address = *(const unsigned int *)(saved + 0xe0);
        frame_width = ((geometry >> 16) & 0x1fff) + 1;
        frame_height = (geometry & 0x1fff) + 1;
        if (!(enabled & (1U << 12)) || saved[0xa7] != 128 ||
            input->group_values[1][3] != 0 || *(const unsigned int *)(saved + 0xe4) != 0 ||
            (address & 0xc0000000U) ||
            !frame_width || frame_width > 8192 || !frame_height || frame_height > 8192 ||
            address < 0x40000U || frame_height > (DRAM_BYTES - address) / (frame_width * 4))
            return 0;
        if (width) *width = frame_width;
        if (height) *height = frame_height;
        if (pitch) *pitch = frame_width * 4;
        return (unsigned int *)(PHYSICAL(address) | UNCACHED);
    }
    surface = &render_surface_dimensions[render_stage_index(source)];
    if (width) *width = surface->width;
    if (height) *height = surface->height;
    if (pitch) *pitch = surface->width * 4;
    return (unsigned int *)(surface->buffers[render_state.current_buffer] | UNCACHED);
}
void x70_compositor_render_exclusive(x70_compositor_render render, void *context)
{
    vglib_lock();
    compositor.render = render;
    compositor.render_context = context;
    vglib_unlock();
}
static int send_render(void)
{
    /* The parameter message stock's UI task posts after its OSD pass, with
     * no display waiters: the replaced frame-render action runs next. */
    static const unsigned int no_waiters[12];
    return vglib_send_parameters(no_waiters) ? -1 : 0;
}
/* A job post names this no-op as its display waiter, which the VGLIB task
 * copies from the message, so the render action can tell it from a stock
 * request. */
static void job_posted(void) { }
static void present_posted(void) { }
static const struct { void (*waiters[6])(void); unsigned int unused[6]; }
    job_parameters = {{job_posted}}, present_parameters = {{present_posted}};
static int job_request(void) { return render_state.display_waiters[0] == job_posted; }
static int present_request(void) { return render_state.display_waiters[0] == present_posted; }
static int send_present(void) { return vglib_send_parameters(&present_parameters) ? -1 : 0; }
int x70_compositor_stock_shown(void) { return stock_shown; }
void x70_compositor_stock_scene(int updating)
{
    if (updating) {
        stock_present.updating = 1;
        barrier();
        return;
    }
    if (StockPresent_updated(&stock_present) && compositor.phase == X70_COMPOSITOR_CLOSED)
        (void)send_present();
}
int x70_compositor_request_render(void)
{
    if (compositor.render_withheld) {
        compositor.render_owed = 1;
        barrier();
        if (compositor.render_withheld ||
            !__sync_lock_test_and_set(&compositor.render_owed, 0)) return 0;
    }
    return send_render();
}
void x70_compositor_withhold_render(int withheld)
{
    compositor.render_withheld = withheld != 0;
    barrier();
    if (!withheld && __sync_lock_test_and_set(&compositor.render_owed, 0))
        (void)send_render();
}
int x70_compositor_post_render(x70_compositor_render job, void *context)
{
    int result;
    if (!job) return -1;
    vglib_lock();
    if (compositor.job) {
        result = compositor.job == job && compositor.job_context == context ? 0 : -16;
        vglib_unlock();
        return result;
    }
    compositor.job_context = context;
    compositor.job = job;
    result = vglib_send_parameters(&job_parameters) ? -1 : 0;
    if (result) compositor.job = 0;
    vglib_unlock();
    return result;
}
unsigned int *x70_compositor_stock_buffer(unsigned int index, void **native_pixmap,
                                          unsigned int *width, unsigned int *height)
{
    int source = render_state.current_source, stage;
    const struct RenderSurfaceDimensions *surface;
    if (index > 1 || source == 8 || source == 10) return 0;
    stage = render_stage_index(source);
    surface = &render_surface_dimensions[stage];
    if (!render_state.surface_objects[stage][index] || !surface->buffers[index]) return 0;
    if (native_pixmap) *native_pixmap = render_state.surface_objects[stage][index];
    if (width) *width = surface->width;
    if (height) *height = surface->height;
    return (unsigned int *)(surface->buffers[index] | UNCACHED);
}
static void retire_waiters(void)
{
    int i;
    for (i = 0; i < 6; ++i) {
        void (*completion)(void) = render_state.display_waiters[i];
        if (completion) {
            render_state.display_waiters[i] = 0;
            completion();
        }
    }
    render_state.completion_status = 0;
}
/* vglib_update_display_surfaces' ordinary single-surface path up to its
 * copy into the undisplayed buffer (render_stage_frame). No display
 * configuration, buffer toggle or completion wait. */
static int render_offscreen(void)
{
    int source, stage;
    unsigned int next;
    const struct RenderSurfaceDimensions *surface;
    output_route_set_requested_level(0x13, 8, 0);
    vglib_lock();
    if (!compositor.capture) {
        /* Cleared since the unlocked check: render normally. */
        vglib_unlock();
        output_route_set_requested_level(0x13, 0, 0);
        return 0;
    }
    source = render_state.current_source;
    if (source == render_state.requested_source &&
        source != 8 && source != 10) {
        stage = render_stage_index(source);
        next = render_next_buffer();
        surface = &render_surface_dimensions[stage];
        if (vglib_select_surface(render_state.surfaces[stage][next]) == 0) {
            render_stage_frame(-1, surface->width, surface->height,
                               render_state.surfaces[stage][next],
                               render_state.surface_objects[stage][next]);
            compositor.capture((const unsigned int *)(surface->buffers[next] | UNCACHED),
                               surface->width * 4, surface->width, surface->height,
                               compositor.capture_context);
        }
    }
    retire_waiters();
    vglib_unlock();
    output_route_set_requested_level(0x13, 0, 0);
    return 1;
}

/* Stock's display update: it draws into the buffer after the one it counts
 * as shown, configures that one and counts it as shown. */
static int update_other(void)
{
    int result;
    handed_buffer = -1;
    stock_updating = 1;
    barrier();
    result = vglib_update_display_surfaces();
    barrier();
    stock_updating = 0;
    return result;
}

/* Present stock's frame through stock's own display update, in the buffer
 * already on the panel. Each update draws into the other buffer and toggles
 * stock's double buffer, and stock's playback goes without its JPEG decode
 * when a frame stock did not request changes that count (X70: DATE FOLDERS'
 * review after the menu closed). Starting from the other buffer makes the
 * update draw, configure and commit the shown one and toggle back to it.
 * Stock's update draws while that buffer is on the panel, and on the camera
 * the panel shows the drawing (X-E2S: the histogram blank for one frame at a
 * half-press); when a closed layer left it there, stock draws the other one
 * first and then this one, still in the count stock had. */
static int present_shown(void)
{
    int source = render_state.current_source, result;
    if (source != render_state.requested_source || source == 8 || source == 10) return -1;
    if (update_owed) {
        update_owed = 0;
        return update_other();
    }
    if (handed_buffer == render_state.current_buffer) {
        /* That buffer is on the panel: draw the other one first, then this
         * one once stock's scene is whole. */
        result = update_other();
        if (result || !stock_present.updating) return result ? result : update_other();
        update_owed = stock_present.owed = 1;
        return 0;
    }
    handed_buffer = -1;
    render_state.current_buffer = render_next_buffer();
    stock_updating = 1;
    barrier();
    result = vglib_update_display_surfaces();
    barrier();
    stock_updating = 0;
    /* A failed update returns before its toggle. */
    if (result) render_state.current_buffer = render_next_buffer();
    return result;
}

static __attribute__((noinline)) void frame_complete(void)
{
    unsigned int i;
    for (i = 0; i < FRAME_OBSERVERS && frame_observers[i]; i++) frame_observers[i]();
}

/* The parameter transition is the stock frame-render entry. GPU resource
 * ownership and display ownership are separate: resident clients can take
 * the display while stock waits for an earlier frame's completion.
 * Suppressed requests still retire their real stock waiters in VGLIB context.
 * A job post presents no stock frame while stock's frame is shown: it can
 * arrive while UILIB is rebuilding its OSD objects, and that half-drawn frame
 * would show over live view. The first job after a layer closes presents
 * stock's frame, or the layer's last image stays on screen. */
int x70_compositor_stock_render(void)
{
    int result;
    x70_compositor_render job;
    void *job_context;
    enum x70_compositor_state phase;
    vglib_lock();
    job = compositor.job;
    job_context = compositor.job_context;
    compositor.job = 0;
    vglib_unlock();
    if (job) job(job_context);
    barrier();
    phase = compositor.phase;
    barrier();
    if (compositor.capture && render_offscreen()) {
        result = 0;
    } else if (phase == X70_COMPOSITOR_CLOSED && !compositor.hold_stock &&
               (present_request() || (job_request() && stock_present.updating)) &&
               (!stock_shown || update_owed) && StockPresent_waits(&stock_present)) {
        retire_waiters();
        result = 0;
    } else if (phase == X70_COMPOSITOR_CLOSED && !compositor.hold_stock && present_request()) {
        if (update_owed) {
            (void)present_shown();
        } else if (!stock_shown) {
            stock_shown = present_shown() == 0;
            /* The panel still has the layer's last frame: again after
             * stock's next update, which may render nothing itself. */
            if (stock_shown) frame_complete();
            else stock_present.owed = 1;
        }
        retire_waiters();
        result = 0;
    } else if (phase == X70_COMPOSITOR_CLOSED && !compositor.hold_stock) {
        if (job_request() && stock_shown) {
            retire_waiters();
            barrier();
            return 0;
        } else {
            x70_compositor_capture observe = compositor.observe;
            unsigned int width, height, pitch;
            const unsigned int *shown = observe ? x70_compositor_stock_frame(&width, &height, &pitch) : 0;
            if (shown) observe(shown, pitch, width, height, compositor.observe_context);
            /* The buffer it draws into is on the panel: draw the shown one
             * first (present_shown keeps off the panel's). */
            if (handed_buffer == render_next_buffer()) present_shown();
            result = update_other();
            stock_shown = !result;
        }
        if (!result) frame_complete();
    } else {
        x70_compositor_render render = compositor.render;
        stock_shown = stock_present.waited = 0;
        retire_waiters();
        if ((phase == X70_COMPOSITOR_ACTIVE || phase == X70_COMPOSITOR_OPENING) && render)
            render(compositor.render_context);
        result = 0;
    }
    barrier();
    return result;
}
/* Kind 0 is a pacing event, not permission to write the LCD's plane source,
 * which shows as a seam across the screen. The stock
 * image callback consumes this flag at the same event stock OSD flips use. */
void x70_compositor_frame_boundary(void)
{
    if (compositor.phase != X70_COMPOSITOR_CLOSED)
        __sync_lock_test_and_set(&frame_due, 1);
}

/* Which of stock's two OSD buffers `address` is, or -1. */
static int stock_buffer(unsigned int address)
{
    int source = render_state.current_source;
    unsigned int i;
    if (source != render_state.requested_source || source == 8 || source == 10) return -1;
    for (i = 0; i < 2; ++i) {
        unsigned int buffer = render_surface_dimensions[render_stage_index(source)].buffers[i];
        if (buffer && PHYSICAL(buffer) == PHYSICAL(address)) return (int)i;
    }
    return -1;
}

/* Give the panel back to stock on the buffer the layer showed last. The
 * layer draws into stock's two buffers in turn, so the one stock's windows
 * read when they were saved has since held other frames of the layer, not
 * stock's: shown again, it stays until stock's next update, about 100 ms
 * (X-E2S camera: the histogram plot missing at a half-press). Stock's count
 * of its shown buffer stays as it is, for playback (present_shown), and its
 * next frame keeps off the buffer on the panel (stock_frame). */
/* The overlays on the panel, copied into the owner's buffer stock shows
 * next: the panel keeps them until stock's next update, as it keeps the
 * owner's layer (an overlay replaces the layer's pixels in its rectangle,
 * so the buffer holds what the panel showed). */
static void bake_overlays(unsigned int shown)
{
    const struct Layer *layer = 0;
    unsigned int i, k, row;
    for (i = 0; i < X70_COMPOSITOR_LAYERS && !layer; ++i)
        if (compositor.layers[i].buffer &&
            PHYSICAL(compositor.layers[i].buffer) == PHYSICAL(shown))
            layer = &compositor.layers[i];
    if (!layer) return;
    for (k = 0; k < X70_COMPOSITOR_OVERLAYS; ++k) {
        const struct Overlay *overlay = &overlays_staged[k];
        int x = overlay->x - layer->view.x + layer->view.source_x;
        int y = overlay->y - layer->view.y + layer->view.source_y;
        int sx = 0, sy = 0, width, height;
        if (!overlay->visible || !overlay->alpha ||
            compositor.layers[X70_COMPOSITOR_LAYERS - 1 - k].buffer) continue;
        width = clip(&x, &sx, (int)overlay->width, (int)overlay->width, (int)layer->width);
        height = clip(&y, &sy, (int)overlay->height, (int)overlay->height, (int)layer->height);
        for (row = 0; width > 0 && row < (unsigned int)(height > 0 ? height : 0); ++row) {
            const unsigned int *from = (const unsigned int *)(overlay->buffer +
                (sy + row) * overlay->pitch + sx * 4u);
            unsigned int *to = (unsigned int *)(UNCACHED | PHYSICAL(layer->buffer +
                (y + row) * layer->pitch + x * 4u));
            int column;
            for (column = 0; column < width; ++column) to[column] = from[column];
        }
    }
}

static void give_back(void)
{
    unsigned char *saved = (void *)&display_saved_bank.contexts[compositor.engine];
    unsigned int mask = *(unsigned int *)(saved + 0xa0), window, shown = 0;
    int index = -1, stock = 0;
    for (window = 0; window < 4 && index < 0; ++window)
        if (mask & (1u << (window * 4))) {
            shown = *(unsigned int *)(saved + 0xb0 + window * 16);
            index = stock_buffer(shown);
        }
    restore_graphics();
    if (index < 0) return;
    bake_overlays(shown);
    mask = *(unsigned int *)(saved + 0xa0);
    for (window = 0; window < 4; ++window) {
        unsigned int *source = (unsigned int *)(saved + 0xb0 + window * 16);
        int found;
        if (!(mask & (1u << (window * 4)))) continue;
        found = stock_buffer(*source);
        if (found < 0) continue;
        if (found != index) *source = shown;
        stock = 1;
    }
    if (stock) handed_buffer = index;
}

/* Called only by the selected engine's stock image-commit wrapper. */
static void apply_owned_frame(void)
{
    enum x70_compositor_state phase = compositor.phase;
    int released = 0;
    if (phase == X70_COMPOSITOR_CLOSED) return;
    barrier();
    if (phase == X70_COMPOSITOR_OPENING) {
        barrier();
        /* Stock's windows as its last update left them: a snapshot taken
         * when the layer opened can predate an update that was drawing then
         * (X-E2S: a DISP change's update, which enables stock's window). */
        while (consume_stock_snapshot(compositor.engine)) { }
        configure_group(compositor.engine);
        save_graphics(compositor.engine);
        compositor.stock_snapshot_valid = 0;
        compositor.owns_graphics = 1;
        /* A close on the other CPU must not be lost during acquisition. */
        __sync_bool_compare_and_swap(&compositor.phase,
            X70_COMPOSITOR_OPENING, X70_COMPOSITOR_ACTIVE);
        while (consume_stock_snapshot(compositor.engine)) { }
        compositor.stock_snapshot_valid = 0;
    }
    if (compositor.phase == X70_COMPOSITOR_ACTIVE) {
        compositor.in_frame = 1;
        if (compositor.frame)
            compositor.frame((unsigned int)dispatch_elapsed_milliseconds(0), compositor.context);
        compositor.in_frame = 0;
        if (compositor.phase == X70_COMPOSITOR_ACTIVE) {
            if (!compositor.manual_windows && layers_shown()) stage();
        } else {
            give_back();
            released = 1;
        }
    } else if (compositor.phase == X70_COMPOSITOR_CLOSING) {
        /* Canceling OPENING has no snapshot; ACTIVE close does. */
        if (compositor.owns_graphics) {
            give_back();
        }
        released = 1;
    }
    if (!stock_output_withheld(compositor.engine)) {
        /* Request the complete native register image, just as stock OSD
         * does. Do not substitute graphics-only writes at the pacing IRQ,
         * or retire the session before the native writer restores it. */
        if (compositor.owns_graphics)
            display_queue_secondary_callbacks(compositor.engine, 0);
        /* Until a layer shows, stock's windows are the panel's. */
        if (!released && !layers_shown() && stock_osd_withheld(compositor.engine)) {
            apply_saved_without_osd(compositor.engine);
            note_published(compositor.engine, 0);
        } else {
            display_apply_saved_state(compositor.engine);
            note_published(compositor.engine, released || !layers_shown());
        }
    }
    /* If another CPU requested close during staging/publication, keep CLOSING until
     * the next timing callback has actually restored the windows. */
    if (released) {
        /* The display callback may be in IRQ context: publish only a flag.
         * A later task-context state poll posts the ordinary UILIB redraw. */
        if (compositor.owns_graphics) compositor.redraw_pending = 1;
        compositor.owns_graphics = 0;
        compositor.stock_snapshot_valid = 0;
        barrier();
        compositor.phase = X70_COMPOSITOR_CLOSED;
    }
}

FM_HOOK_WORD((unsigned int)&vglib_parameter_transitions[0].action,
              &x70_compositor_stock_render, &vglib_update_display_surfaces, FM_PHASE_STARTUP);


/* VGLIB publishes complete descriptions; display IRQ callbacks only read
 * the selected slot. Never expose a half-updated packet across CPUs. */
struct PassiveWindows {
    struct x70_compositor_bitmap bitmaps[3];
    unsigned char stock[16];
    unsigned int position,count,enabled;
    unsigned char alpha;
};
X70_SHARED static struct PassiveWindows passive[2][2];
X70_SHARED static volatile unsigned int passive_slot[2];

static void stage_passive(unsigned int engine,const struct PassiveWindows *state)
{
    unsigned int i,j,window=state->count?3:0;
    unsigned char *saved=(void *)&display_saved_bank.contexts[engine];
    for(j=0;j<16;j++)saved[0x9c+12+window*16+j]=state->stock[j];
    saved[0x9c+8+window]=state->alpha;
    display_input_bank.contexts[engine].group_values[1][window]=state->position;
    display_set_range_enabled(engine,1,255,0);
    /* A retained presentation always includes its completed stock surface,
     * even when stock found no OSD objects. That freshly cleared surface is
     * transparent; keeping it selected also preserves the normal completion
     * witness while a full-screen retained foreground covers it. */
    display_set_range_enabled(engine,1,window,state->enabled);
    for(i=0;i<state->count;i++) {
        const struct x70_compositor_bitmap *b=&state->bitmaps[i];
        stage_bitmap(engine,2-i,b);
    }
}

/* Both stock output dispatchers pass through here before their register
 * stores and completion callbacks. Reapply retained windows even when a
 * video producer or an output transition has rebuilt the graphics shadow. */
X70_SHARED static x70_compositor_commit commit_observers[4];
X70_SHARED static x70_compositor_stock_prepare stock_prepare_observer;
int x70_compositor_observe_commit(x70_compositor_commit observer)
{
    unsigned int i;
    if(!observer)return -22;
    for(i=0;i<4;i++) {
        if(commit_observers[i]==observer)return 0;
        if(__sync_bool_compare_and_swap(&commit_observers[i],
                (x70_compositor_commit)0,observer)) {
            barrier();
            return 0;
        }
        if(commit_observers[i]==observer)return 0;
    }
    return -28;
}
int x70_compositor_register_stock_prepare(x70_compositor_stock_prepare callback)
{
    if(!callback)return -22;
    if(__sync_bool_compare_and_swap(&stock_prepare_observer,
            (x70_compositor_stock_prepare)0,callback)) {
        barrier();
        return 0;
    }
    barrier();
    return stock_prepare_observer==callback?0:-28;
}
void x70_compositor_apply_saved(unsigned int engine)
{
    unsigned int i;
    unsigned int processing=display_runtime_bank.contexts[engine].processing;
    unsigned int slot=passive_slot[engine];
    const struct PassiveWindows *state=&passive[engine][slot];
    int stock_path, owned_frame = 0;
    unsigned int committed;
    int stock_committed;
    barrier();
    stock_path=compositor.phase==X70_COMPOSITOR_CLOSED && !compositor.capture &&
       !display_context_selection.alternate_source;
    if (engine == compositor.engine && compositor.phase != X70_COMPOSITOR_CLOSED &&
        !(compositor.phase == X70_COMPOSITOR_OPENING && stock_updating) &&
        !display_runtime_bank.contexts[engine].pending &&
        __sync_lock_test_and_set(&frame_due, 0)) {
        apply_owned_frame();
        owned_frame = 1;
    }
    if(state->count && stock_path)
        stage_passive(engine,state);
    if (!owned_frame && engine == compositor.engine && compositor.owns_graphics &&
        compositor.phase == X70_COMPOSITOR_ACTIVE && !compositor.manual_windows)
        stage();
    if(processing==1 && stock_path && stock_prepare_observer)
        stock_prepare_observer(engine,state->count?3:0);
    stock_committed = !owned_frame && !stock_output_withheld(engine);
    if (stock_committed && (!compositor.owns_graphics || !layers_shown()) &&
        stock_osd_withheld(engine)) {
        apply_saved_without_osd(engine);
        note_published(engine, 0);
    } else {
        if (stock_committed) {
            display_apply_saved_state(engine);
            note_published(engine, !compositor.owns_graphics || !layers_shown());
        }
        apply_stock_marks(engine);
    }
    /* An owned frame applies a complete output image, like a stock commit. */
    committed = owned_frame && !stock_output_withheld(engine) ? 1 : processing;
    for(i=0;i<4;i++) {
        x70_compositor_commit observer=commit_observers[i];
        if(observer)observer(engine,committed);
    }
    /* Owned overlay images synthesize committed=1 above. They must never
     * feed a live-picture redraw back into their own presenter. */
    if (FM_Screen_publishOutput)
        FM_Screen_publishOutput(compositor.engine, engine, stock_committed ? processing : 0);
}
FM_HOOK_CALL(display_apply_saved_engine0,display_apply_saved_state,1,x70_compositor_apply_saved);
FM_HOOK_CALL(display_apply_saved_engine1,display_apply_saved_state,1,x70_compositor_apply_saved);

int x70_compositor_present_bitmaps(unsigned int engine,
    const struct x70_compositor_bitmap *bitmaps,unsigned int count)
{
    unsigned int i,j;
    unsigned char *saved;
    struct PassiveWindows *next;
    unsigned int previous,slot;
    if(engine>1 || count>3 || (count && !bitmaps) ||
        compositor.phase!=X70_COMPOSITOR_CLOSED || compositor.capture ||
        display_context_selection.alternate_source || stock_output_withheld(engine) ||
        !display_runtime_bank.contexts[engine].initialized)return -1;
    for(i=0;i<count;i++) {
        const struct x70_compositor_bitmap *b=&bitmaps[i];
        unsigned int address=(unsigned int)b->pixels;
        if(address<UNCACHED || address>=UNCACHED_END || (address&3) ||
           !b->pitch || (b->pitch&3) || b->pitch>16384 ||
           !b->width || b->width>b->pitch/4 || b->width>8192 ||
           !b->height || b->height>8192 || b->height>(UNCACHED_END-address)/b->pitch ||
           b->x<0 || b->y<0 || b->x>32767 || b->y>32767)return -1;
    }
    /* Stock has just rebuilt window 0. Retain its exact packet separately
     * from the staged overlay windows so later publications cannot mistake
     * an overlay in window 0 for the stock surface. */
    previous=passive_slot[engine];slot=previous^1;
    next=&passive[engine][slot];
    saved=(void *)&display_saved_bank.contexts[engine];
    for(j=0;j<16;j++)next->stock[j]=saved[0x9c+12+j];
    next->alpha=saved[0x9c+8];
    next->position=display_input_bank.contexts[engine].group_values[1][0];
    next->enabled=*(unsigned int *)(saved+0xa0)&1;
    for(i=0;i<count;i++)next->bitmaps[i]=bitmaps[i];
    /* A diagnostic tile alone must preserve stock's window enable. */
    if(count)next->enabled=1;
    if(count<3 && tile_provider && tile_provider(engine,&next->bitmaps[count]))++count;
    next->count=count;
    barrier();passive_slot[engine]=slot;
    stage_passive(engine,next);
    /* THROUGH may retire callbacks while processing is clear. Publish only
     * graphics here, leaving video flags and completion queues stock-owned. */
    if(count || passive[engine][previous].count)x70_compositor_publish_graphics(engine);
    return 0;
}
