#ifndef FM_GL_DISPLAY_H
#define FM_GL_DISPLAY_H

#include "fm_gl_errors.h"

#include "fm_frame_schedule.h"
#include "fm_gl.h"
#include "fm_rect.h"

/* Full-screen GL ES 1.1 frames on the output while stock OSD drawing is
 * suppressed: an exclusive compositor session, a private context and pixmap
 * surfaces on the VGLIB task. Retained updates use a spare tiled color image
 * when available; a full-repaint view can draw directly to either scanout buffer. */
#define FM_GL_DAMAGE_RECTS 32u
#define FM_GL_PAINTED_RECTS 8u
/* Rectangles outside which no damaged pixel needs its straight-alpha
 * conversion. A view that knows which of its damaged pixels can still be
 * premultiplied color fills this list; the display then converts only the
 * damage inside it. A list that would not fit is grown, never truncated, so a
 * full list still holds every pixel that needs the conversion. */
#define FM_GL_RESOLVE_RECTS 32u
struct FM_GLDamage {
    int left, top, right, bottom;
    /* Zero uses the bounding rectangle. Views supply disjoint entries;
     * accumulated scanout exports may overlap. */
    unsigned int count;
    struct FM_Rect rectangles[FM_GL_DAMAGE_RECTS];
    unsigned int opaque; /* Every damaged pixel is covered by opaque drawing. */
    /* The optional straight-alpha resolve list. resolve_known == 0 keeps the
     * whole damage: any damaged pixel may hold premultiplied color. With
     * resolve_known, every damaged pixel outside the list is already opaque,
     * empty or black, and the display converts only damage intersected with
     * the list. A view that cannot classify an item leaves resolve_known 0;
     * it never drops a pixel that needs the conversion, and a list that does
     * not fit is grown rather than truncated. */
    unsigned int resolve_known;
    unsigned int resolve_count;
    struct FM_Rect resolve[FM_GL_RESOLVE_RECTS];
};
/* The straight-alpha resolve pass's rectangles: each damage rectangle, or
 * each damage rectangle intersected with the view's resolve list. Emits
 * nothing for a known-empty list. Every emitted rectangle lies inside the
 * damage, so the pass never touches unchanged, already-straight pixels. */
struct FM_GLResolve {
    const struct FM_GLDamage *damage;
    unsigned int outer, inner;
};
static inline void FM_GLResolve_begin(struct FM_GLResolve *resolve,
                                      const struct FM_GLDamage *damage)
{
    resolve->damage = damage;
    resolve->outer = resolve->inner = 0;
}
static inline int FM_GLResolve_next(struct FM_GLResolve *resolve,
                                    struct FM_Rect *out)
{
    const struct FM_GLDamage *damage = resolve->damage;
    const unsigned int outer_count = damage->count ?
        (damage->count <= FM_GL_DAMAGE_RECTS ? damage->count : FM_GL_DAMAGE_RECTS) : 1u;
    /* A count that cannot be the view's own is no list at all: converting the
     * whole damage is always safe, dropping entries is not. */
    const int known = damage->resolve_known && damage->resolve_count <= FM_GL_RESOLVE_RECTS;
    const struct FM_Rect bounds = {
        damage->left, damage->top, damage->right, damage->bottom};
    while (resolve->outer < outer_count) {
        const struct FM_Rect rect = damage->count ?
            damage->rectangles[resolve->outer] : bounds;
        while (resolve->inner < (known ? damage->resolve_count : 1u)) {
            const struct FM_Rect listed = known ?
                damage->resolve[resolve->inner] : rect;
            struct FM_Rect part;
            ++resolve->inner;
            part.left = rect.left > listed.left ? rect.left : listed.left;
            part.top = rect.top > listed.top ? rect.top : listed.top;
            part.right = rect.right < listed.right ? rect.right : listed.right;
            part.bottom = rect.bottom < listed.bottom ? rect.bottom : listed.bottom;
            if (part.right > part.left && part.bottom > part.top) {
                *out = part;
                return 1;
            }
        }
        resolve->inner = 0;
        ++resolve->outer;
    }
    return 0;
}
/* GPU_DONE follows the scanout export's return. EXPORT_DONE marks that
 * return, after a successful visible frame is queued for an output boundary.
 * Engine interrupts are progress hints and never publish a buffer. The view's
 * finish_draw releases its snapshot before the export waits, so layout may
 * overlap GPU work; the next draw waits for the export to return. */
enum FM_GLFrameEvent {
    FM_GL_SUBMIT, FM_GL_GPU_DONE, FM_GL_EXPORT_DONE, FM_GL_OUTPUT_BOUNDARY,
    FM_GL_EMPTY_FRAME,
    /* IRQ context during an export wait: a 3D-list (LIST_IRQ) or copy-engine
     * (COPY_IRQ) completion was observed. These bits do not identify which
     * resource completed. The view may prepare its next frame. */
    FM_GL_LIST_IRQ, FM_GL_COPY_IRQ,
    /* Debug builds only, between SUBMIT and GPU_DONE of a frame whose export
     * converts alpha: drawing finished, then the conversion finished. */
    FM_GL_DRAWN, FM_GL_RESOLVED
};
struct FM_GLBandRows { unsigned int top, bottom; };
struct FM_GLBandDamage {
    struct FM_GLBandRows missed, changed, drawn;
    /* Optional straight-alpha resolve list for the drawn rows, in band rows
     * and output columns, valid until the next draw_band. NULL converts every
     * drawn row; a list holds every pixel that can still be premultiplied. */
    const struct FM_Rect *resolve;
    unsigned int resolve_count;
};
struct FM_GLView {
    int (*create)(void *context);                    /* VGLIB, context current: make GL objects; 0 or < 0 */
    void (*draw)(void *context, unsigned int now_ms); /* VGLIB, context current, viewport set */
    void (*initialized)(void *context); /* VGLIB, after hidden initialization and binding restoration. */
    void (*destroy)(void *context);                  /* VGLIB, context current: delete GL objects */
    void (*display_failed)(void *context); /* The display closed after an error: its state is FM_GL_FAILED. */
    /* A revision is visible: at an output boundary, or already on screen for
     * an unchanged retained update. Flags only; output IRQ or VGLIB context. */
    void (*presented)(void *context);
    void (*after_present)(void *context); /* VGLIB task: a frame reached the screen. */
    /* Optional retained-color path. VGLIB prepares a clipped update before
     * binding a persistent tiled target; finish_draw releases that snapshot
     * after drawing, including empty updates and binding failures. 1 defers, <0 fails. */
    int (*prepare_draw)(void *context, struct FM_GLDamage *damage);
    void (*finish_draw)(void *context);
    /* A prepared frame could not be exported. Repaint it on the next request. */
    void (*discarded)(void *context);
    void *context;
    /* Draw overwrites every color pixel; previous contents need no import. */
    unsigned int full_repaint;
    /* Draw fully repaints damage from clear or opaque coverage, producing
     * premultiplied RGB. Resolve that damage to straight storage before export;
     * unchanged pixels stay straight and must never enter a later blend. */
    unsigned int premultiplied_alpha;
    /* Optional, with premultiplied_alpha: called right after draw, before
     * finish_draw, disjoint rectangles holding every pixel draw wrote other
     * than transparent black, the only pixels the resolve changes, widened to
     * multiples of `tile`. FM_GL_PAINTED_RECTS + 1 when unknown. */
    unsigned int (*painted)(void *context, unsigned int tile,
                            struct FM_Rect out[FM_GL_PAINTED_RECTS]);
    unsigned int depth_bits; /* Minimum depth precision; zero needs no depth buffer. */
    unsigned int render_scale_percent; /* 0 means 100; the display target stays native-sized. */
    /* Optional scratch-backed presentation. Configure before prepare_draw
     * (zero bands selects retained color). draw prepares the batch, then
     * draw_band returns changed rows and the rows repainted, including any
     * missed rows supplied by the caller. All rows are relative to the slice.
     * A zero return leaves that slice alone, and a negative return fails the
     * frame. Keep pending damage until
     * bands_queued confirms the updated scanout was queued. */
    void (*configure_bands)(void *context, unsigned int bands, unsigned int rows,
                            unsigned int row_alignment, int repaint);
    int (*draw_band)(void *context, unsigned int band, unsigned int viewport_y,
                     struct FM_GLBandDamage *damage);
    void (*bands_queued)(void *context);
    /* The display output moved to another panel: the next draw repaints the
     * whole page, since the retained backing was scaled for the old one. */
    void (*panel_changed)(void *context);
    /* VGLIB: the display's targets have another size (FM_GLDisplay_matchOutput)
     * and hold nothing yet. */
    void (*resized)(void *context, unsigned int width, unsigned int height);
    /* Passive, bounded timestamps. OUTPUT_BOUNDARY runs in timing IRQ context. */
    void (*frame_event)(void *context, enum FM_GLFrameEvent event);
};
enum FM_GLDisplayState { FM_GL_CLOSED, FM_GL_OPENING, FM_GL_RUNNING,
                         FM_GL_CLOSING, FM_GL_FAILED };
struct FM_GLStats {
    unsigned int width, height, buffers, frames, flips, fps, shown_fps, total_ms;
    unsigned int bind_t, submit_t, draw_t, restore_t; /* tenths of a ms, last second */
    unsigned int last_draw_ms, last_flip_wait_ms;    /* whole ms, most recent frame */
    int error; unsigned int gl_error, egl_error, depth_bits, stencil_bits;
    unsigned int render_width, render_height;
    unsigned int opens; /* Number of open attempts for this display object. */
    unsigned int shows; /* Successful shows since the display last opened. */
};
/* Memory the display uses; the display allocates nothing. */
struct FM_GLDisplayStorage {
    unsigned int *retained;      unsigned int retained_bytes;  /* uncached, 4 KiB aligned */
    unsigned char *pixel_band;   unsigned int pixel_band_bytes; /* uncached, 128 aligned */
    unsigned char *render_stack; unsigned int render_stack_bytes; /* cached, 32 aligned */
};
/* Spare memory, then the graphics heap, as the display placed them before it
 * took caller storage. 0, or < 0 when a part cannot be reserved. */
int FM_GLDisplayStorage_reserveStock(struct FM_GLDisplayStorage *storage,
                                     unsigned int width, unsigned int height,
                                     unsigned int retained);
void FM_GLDisplayStorage_releaseStock(struct FM_GLDisplayStorage *storage);
struct gl_session {
    unsigned int display;
    struct egl_configuration *configuration;
    struct FM_GLContextConfig config;
    void *pixmap_surfaces[3], *context;
    struct thread_view *thread;
    struct graphics_buffer_mapping *command_buffer;
    struct FM_GLView view;
    unsigned int view_started, surface_count;
    unsigned int scale_texture, scale_framebuffer;
    void *stock_pixmaps[2];
    void *pixmaps[3];
    unsigned int second_ms, second_frames, second_flips, total_ms_sum;
    unsigned int stage_sum[4];
    unsigned int close_started_ms;
};
struct export_band { unsigned int top, bottom; };

/* Caller storage. Every former file-static of gl.c's session lives here. */
struct FM_GLDisplay {
    struct gl_session session;
    struct FM_GLStats stats;
    enum FM_GLDisplayState session_state;
    unsigned int continuous, uncapped, render_queued;
    struct FM_FrameSchedule schedule;
    /* The display's task while it renders; what the last run did. */
    unsigned int render_task, follow_up_queued;
    enum FM_FrameOutcome outcome;
    unsigned int failed, released;
    unsigned int gl_visible, initializing;
    unsigned int *targets[3];
    unsigned int *shown_pixels;
    unsigned int *extra_buffer;
    unsigned int extra_buffer_allocation;
    unsigned char *pixel_band;
    unsigned int pixel_band_allocation;
    unsigned int tiled_targets[3];
    struct FM_GLDamage active_damage, completed_damage;
    unsigned int output_ms, output_period_ms, output_updating;
    unsigned int presentation_pending;
    unsigned int empty_presentation;
    unsigned int copy_target_plus1;
    int layer;
    unsigned int frame_completed_ms;
    unsigned int draw_deferred;
    unsigned int idle_pixmap_unbind;
    unsigned int flip;
    unsigned int open_poll_queued, close_poll_queued;
    struct FM_GLDamage missing_export[2];
    struct export_band exporting_band;
    unsigned int exporting_target, export_epoch;
    unsigned char *render_stack;
    struct FM_GLDisplayStorage stock_storage;
    unsigned int resize_wanted; /* matchOutput until VGLIB has changed the targets */
    unsigned int context_lost; /* FM_GLDisplay_contextLost until the next release */
    unsigned int *storage_retained;
    unsigned int storage_retained_bytes;
    unsigned char *storage_pixel_band;
    unsigned int storage_pixel_band_bytes;
    unsigned char *storage_render_stack;
    unsigned int storage_render_stack_bytes;
    /* The retained backing holds a whole drawn frame (FM_GLDisplay_presentRetained). */
    unsigned int backing_drawn, present_retained;
};

int FM_GLDisplay_open(struct FM_GLDisplay *display, const struct FM_GLView *view,
                      const struct FM_GLContextConfig *config,
                      const struct FM_GLDisplayStorage *storage, int hidden);
int FM_GLDisplay_show(struct FM_GLDisplay *display);
/* Right after the first show since open (stats shows 1): make the frame last
 * drawn into the retained backing, drawn while hidden, the first output, then
 * draw once more. The caller vouches that it is current. Otherwise the next
 * draw is first. */
void FM_GLDisplay_presentRetained(struct FM_GLDisplay *display);
/* UI task, hidden display: make its targets the size of stock's present
 * output. 0 when they are, 1 while stock or the change is under way (ask
 * again), < 0 when this display cannot draw for that output. The same memory
 * and context serve every size. */
int FM_GLDisplay_matchOutput(struct FM_GLDisplay *display);
void FM_GLDisplay_hide(struct FM_GLDisplay *display);
int FM_GLDisplay_hidden(const struct FM_GLDisplay *display);
void FM_GLDisplay_close(struct FM_GLDisplay *display);
/* Any task: the platform is about to terminate the EGL display under this
 * display's context. Nothing binds the old context again; close it and open
 * a new one. */
void FM_GLDisplay_contextLost(struct FM_GLDisplay *display);
enum FM_GLDisplayState FM_GLDisplay_state(const struct FM_GLDisplay *display);
int FM_GLDisplay_released(const struct FM_GLDisplay *display);
unsigned int FM_GLDisplay_presentationTime(const struct FM_GLDisplay *display,
                                           unsigned int periods_ahead);
/* Any task: draw a frame. From inside a draw, the frame follows at the next
 * output boundary, or through the UI task while the display is hidden. */
void FM_GLDisplay_requestFrame(struct FM_GLDisplay *display);
/* X-T3 only: runs a hidden session's frame that is waiting for an output pass it will not get. */
void FM_GLDisplay_pumpHidden(struct FM_GLDisplay *display);
/* From draw: present nothing, and draw again. */
void FM_GLDisplay_deferFrame(struct FM_GLDisplay *display);
/* From draw: present nothing; the next request draws. */
void FM_GLDisplay_skipFrame(struct FM_GLDisplay *display);
void FM_GLDisplay_restoreDrawTarget(struct FM_GLDisplay *display);
void FM_GLDisplay_setContinuous(struct FM_GLDisplay *display, int continuous);
void FM_GLDisplay_setUncapped(struct FM_GLDisplay *display, int uncapped);
const struct FM_GLStats *FM_GLDisplay_stats(const struct FM_GLDisplay *display);
/* The display's allocator statistics; zero for an allocator it does not use. */
void FM_GLDisplay_memory(const struct FM_GLDisplay *display,
                         struct FM_AllocatorStats *graphics_heap,
                         struct FM_AllocatorStats *native_memory);
struct FM_GLDisplay *FM_GLDisplay_presenting(void);
/* The render stack this library uses; a display without caller storage
 * reserves it itself. */
unsigned int FM_GLDisplay_renderStackBytes(void);

/* Member offsets in struct FM_GLDisplay, for read-only tests that observe a
 * caller's display storage by address. */
enum FM_GLDisplayMember {
    FM_GL_DISPLAY_STATS,
    FM_GL_DISPLAY_SESSION_STATE,
    FM_GL_DISPLAY_TARGETS,
    FM_GL_DISPLAY_FLIP,
    FM_GL_DISPLAY_EXTRA_BUFFER_ALLOCATION,
    FM_GL_DISPLAY_RENDER_STACK,
    FM_GL_DISPLAY_REQUESTED,
    FM_GL_DISPLAY_RENDER_QUEUED,
    FM_GL_DISPLAY_MEMBER_COUNT
};
extern unsigned int FM_GLDisplay_memberOffsets[FM_GL_DISPLAY_MEMBER_COUNT];
unsigned int FM_GLDisplay_memberOffset(unsigned int member);

#endif
