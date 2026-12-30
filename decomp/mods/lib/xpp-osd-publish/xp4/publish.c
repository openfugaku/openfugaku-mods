/* lib/xpp-osd-publish on the X-Processor 4 (X-T3 5.11): the same producer interface as the
 * X-T20 adapter (include/xpp_osd_publish.h), consumed at the stock present instead of at a
 * VGLIB output call. The X-T3 present function osd_present_display is already hooked by
 * lib/menu/screen-overlays, which runs the registered painters over the display pixmap, so a
 * second hook on it would conflict. This library registers one passive painter there and
 * blends the staged frame into the pixmap with lib/osd-image. See xp4_output_hook.c for the
 * display acknowledgement.
 *
 * The staging frame is allocated from the lifetime heap while the publisher is active or a
 * producer writes, and released when it is deactivated, so a closed Focal UI holds no
 * memory. Deactivating drops the retained frame; the next show renders a new one. */
#include "fm_mod_pages.h"
#include "x70mod.h"
#include "fm_event.h"
#include "x70_lifetime.h"
#include "x70_osd_frame.h"
#include "x70_screen_overlay.h"
#include "xpp_osd_publish.h"
#include "xpp_cache_va.h"
#include "../publish_internal.h"
#include "xp4_internal.h"

#define XPP_OSD_MODE_REC 3u
#define XPP_OSD_MODE_SETUP_REC 5u

extern volatile unsigned char ui_mode;
extern int dispatch_get_milliseconds(int *milliseconds);

unsigned char *xpp_osd_publish_staging;
static unsigned int xpp_osd_publish_lock;
static unsigned int xpp_osd_publish_writer_open;
static unsigned int xpp_osd_publish_next_sequence;
static unsigned int xpp_osd_publish_redraw_pending;
unsigned int xpp_osd_publish_unpublished_redraws;
/* The staged frame is converted in place to the stock pixel order when it is committed, so the
 * present only blits. Set when every pixel of the committed frame is opaque. */
static unsigned int xpp_osd_publish_opaque;
/* Set by a full-screen producer: the commit forces alpha to 0xff in its convert loop, so the
 * frame replaces the pixmap and no GPU texture alpha lets the live view layer show through.
 * Cleared when the publisher is deactivated. */
unsigned int xpp_osd_publish_force_opaque;
/* The page shows the live image (xpp_osd_publish_set_live_image), and what the last begun
 * stock-order frame was; the second is guarded by the publish lock. */
unsigned int xpp_osd_publish_live_image, xpp_osd_publish_live_frame;
/* Set while the open write is a begin_stock_opaque frame: the commit does not convert it. */
static unsigned int xpp_osd_publish_writer_stock_order;
/* The published frame is the recorded backing, not the staging block. */
unsigned int xpp_osd_publish_lazy;
/* Stand-in for the frame that begin_stock_opaque hands out; the lazy copy never writes it. */
static unsigned int xpp_osd_publish_lazy_stub[4];
/* One output row for the viewfinder stretch: a lazy backing row fills XP4_GL_FRAME_WIDTH words
 * (900 on the X-T4, which renders natively at 900x600). */
unsigned int xpp_osd_publish_row[XP4_GL_FRAME_WIDTH > XPP_OSD_PUBLISH_WIDTH ?
                                 XP4_GL_FRAME_WIDTH : XPP_OSD_PUBLISH_WIDTH] X70_DATA_REGION_LATE(osd_publish_row);
/* Milliseconds: begin_stock_opaque return, commit entry, painter entry, after the replace, after
 * the cache clean; the stamps of the latest frame. */
volatile unsigned int xpp_osd_publish_paint_stage_ms_record[5];

void xpp_osd_publish_stamp(unsigned int stage)
{
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    xpp_osd_publish_paint_stage_ms_record[stage] = (unsigned int)milliseconds;
}

volatile unsigned int xpp_osd_publish_active_record;
volatile unsigned int xpp_osd_publish_published_record;
volatile unsigned int xpp_osd_publish_copied_record;
volatile unsigned int xpp_osd_publish_copied_buffer_record;
volatile unsigned int xpp_osd_publish_copy_count_record;
volatile unsigned int xpp_osd_publish_output_calls_record;
volatile unsigned int xpp_osd_publish_last_skip_record;
/* Copied, inactive, no frame, contended, unsupported display, a screen that scans the body's own frame. */
volatile unsigned int xpp_osd_publish_skip_counts_record[6];
volatile unsigned int xpp_osd_publish_redraw_counts_record[3];
volatile unsigned int xpp_osd_publish_staging_failures_record;
static xpp_osd_publish_output_observer xpp_osd_publish_observer;

/* Last sequence painted into each stock pixmap, by pixmap address; epoch changes invalidate both. */
#define XP4_PIXMAPS 4u
#define XP4_BANDS (XPP_OSD_PUBLISH_HEIGHT / XP4_BAND_ROWS)
static struct {
    const unsigned int *pixels;
    unsigned int sequence, epoch, words, display;
    /* Bands (bit b % 32 of word b / 32) the frames since this pixmap was painted changed. */
    unsigned int missing[2];
} xpp_osd_publish_painted[XP4_PIXMAPS];
/* Rows detiled by the latest paint, bands of them, full paints, partial paints. */
volatile unsigned int xpp_osd_publish_paint_rows_record[4];

static void xpp_osd_publish_note_bands(unsigned int first, unsigned int last)
{
    unsigned int i, b;
    for (b = first; b <= last && b < XP4_BANDS; ++b)
        for (i = 0; i < XP4_PIXMAPS; ++i)
            xpp_osd_publish_painted[i].missing[b >> 5] |= 1u << (b & 31u);
}


/* The frame being committed changed output rows top..bottom (exclusive); called between begin and
 * commit, so the paint, which takes the same lock, sees it whole. */
void xpp_osd_publish_note_damage_rows(int top, int bottom)
{
    if (top < 0) top = 0;
    if (bottom > (int)XPP_OSD_PUBLISH_HEIGHT) bottom = (int)XPP_OSD_PUBLISH_HEIGHT;
    if (bottom <= top) return;
    xpp_osd_publish_note_bands((unsigned int)top / XP4_BAND_ROWS,
                               ((unsigned int)bottom - 1u) / XP4_BAND_ROWS);
    xpp_osd_publish_scanout_note_rows((unsigned int)top, (unsigned int)bottom);
}


/* The frame changed the output rectangle [left, right) x [top, bottom). */
void xpp_osd_publish_note_damage_rect(int left, int top, int right, int bottom)
{
    xpp_osd_publish_note_damage_rows(top, bottom);
    if (top < 0) top = 0;
    if (bottom > (int)XPP_OSD_PUBLISH_HEIGHT) bottom = (int)XPP_OSD_PUBLISH_HEIGHT;
    if (bottom <= top) return;
    if (left < 0) left = 0;
    if (right > (int)XPP_OSD_PUBLISH_WIDTH) right = (int)XPP_OSD_PUBLISH_WIDTH;
    if (right <= left) return;
    xpp_osd_publish_scanout_note_columns((unsigned int)left, (unsigned int)right);
}

/* Damage unknown: every row. */
void xpp_osd_publish_note_damage_all(void)
{
    xpp_osd_publish_note_damage_rows(0, (int)XPP_OSD_PUBLISH_HEIGHT);
    xpp_osd_publish_scanout_note_columns(0, XPP_OSD_PUBLISH_WIDTH);
}
volatile unsigned int xpp_osd_publish_paint_epoch = 1;
volatile unsigned int xpp_osd_publish_paint_skipped_record;

void xpp_osd_publish_paint_invalidate(void)
{
    __atomic_add_fetch(&xpp_osd_publish_paint_epoch, 1u, __ATOMIC_RELAXED);
    xpp_osd_publish_scanout_invalidate();
}

void xpp_osd_publish_drawn_over(void)
{
    const unsigned int *pixels = x70_osd_frame_pixels();
    unsigned int i;
    for (i = 0; i < XP4_PIXMAPS; ++i)
        if (xpp_osd_publish_painted[i].pixels == pixels) xpp_osd_publish_painted[i].epoch = 0;
}

static int xpp_osd_publish_painted_already(const unsigned int *pixels, unsigned int words,
                                           unsigned int sequence)
{
    unsigned int i, epoch = __atomic_load_n(&xpp_osd_publish_paint_epoch, __ATOMIC_RELAXED);
    for (i = 0; i < XP4_PIXMAPS; ++i)
        if (xpp_osd_publish_painted[i].pixels == pixels)
            return xpp_osd_publish_painted[i].sequence == sequence &&
                   xpp_osd_publish_painted[i].epoch == epoch &&
                   xpp_osd_publish_painted[i].words == words;
    return 0;
}

/* The bands this pixmap lacks, when it is the one recorded at this epoch for this display;
 * 0 when the whole frame must be copied. */
static int xpp_osd_publish_missing_bands(const unsigned int *pixels, unsigned int words,
                                         unsigned int display, unsigned int missing[2])
{
    unsigned int i, epoch = __atomic_load_n(&xpp_osd_publish_paint_epoch, __ATOMIC_RELAXED);
    for (i = 0; i < XP4_PIXMAPS; ++i)
        if (xpp_osd_publish_painted[i].pixels == pixels) {
            if (xpp_osd_publish_painted[i].epoch != epoch ||
                xpp_osd_publish_painted[i].words != words ||
                xpp_osd_publish_painted[i].display != display) return 0;
            missing[0] = xpp_osd_publish_painted[i].missing[0];
            missing[1] = xpp_osd_publish_painted[i].missing[1];
            return 1;
        }
    return 0;
}

/* The slot of this address, else the other slot of a pair that never held it (the older one). */
static void xpp_osd_publish_painted_record(const unsigned int *pixels, unsigned int words,
                                           unsigned int sequence, unsigned int display)
{
    unsigned int i, slot = XP4_PIXMAPS;
    for (i = 0; i < XP4_PIXMAPS; ++i)
        if (xpp_osd_publish_painted[i].pixels == pixels) slot = i;
    if (slot == XP4_PIXMAPS) {
        slot = 0;
        for (i = 1; i < XP4_PIXMAPS; ++i)
            if (xpp_osd_publish_painted[i].epoch < xpp_osd_publish_painted[slot].epoch) slot = i;
    }
    xpp_osd_publish_painted[slot].pixels = pixels;
    xpp_osd_publish_painted[slot].words = words;
    xpp_osd_publish_painted[slot].sequence = sequence;
    xpp_osd_publish_painted[slot].display = display;
    xpp_osd_publish_painted[slot].missing[0] = xpp_osd_publish_painted[slot].missing[1] = 0;
    xpp_osd_publish_painted[slot].epoch = __atomic_load_n(&xpp_osd_publish_paint_epoch, __ATOMIC_RELAXED);
}

int xpp_osd_publish_try_lock(void)
{
    unsigned int expected = 0;
    return __atomic_compare_exchange_n(&xpp_osd_publish_lock, &expected, 1, 0,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

void xpp_osd_publish_unlock(void)
{
    xpp_osd_publish_barrier();
    __atomic_store_n(&xpp_osd_publish_lock, 0, __ATOMIC_RELEASE);
}

int xpp_osd_publish_mode_supported(unsigned int mode)
{
    return (mode == XPP_OSD_MODE_REC || mode == XPP_OSD_MODE_SETUP_REC) &&
        xpp_osd_publish_scanout_available();
}

int xpp_osd_publish_display_memory_free(void)
{
    return xpp_osd_publish_scanout_available();
}

int xpp_osd_publish_begin(unsigned char **rgba)
{
    if (!rgba) return XPP_OSD_PUBLISH_ARGUMENT;
    if (!xpp_osd_publish_try_lock()) return XPP_OSD_PUBLISH_BUSY;
    if (xpp_osd_publish_writer_open) {
        xpp_osd_publish_unlock();
        return XPP_OSD_PUBLISH_STATE;
    }
    if (!xpp_osd_publish_staging) {
        /* The mods' reserved block of the stock graphics pool (x70_malloc takes frames this big
         * from it), held for life: stock never hands that block to anyone else, so the retained
         * frame that is copied into the pixmap on every present can never be a stock writer's. */
        xpp_osd_publish_staging = x70_malloc(XPP_OSD_PUBLISH_FRAME_BYTES);
        if (!xpp_osd_publish_staging) {
            ++xpp_osd_publish_staging_failures_record;
            xpp_osd_publish_unlock();
            return XPP_OSD_PUBLISH_STATE;
        }
    }
    xpp_osd_publish_writer_open = 1;
    *rgba = xpp_osd_publish_staging;
    return XPP_OSD_PUBLISH_OK;
}

/* Straight RGBA bytes to the stock pixel order, in place: memory bytes A,B,G,R, a little-endian
 * word with alpha in bits 0..7 and red in bits 24..31. The producer fills every pixel of each
 * frame, so no RGBA is read after the commit. */
static void xpp_osd_publish_convert_staging(void)
{
    unsigned int *pixels = (unsigned int *)xpp_osd_publish_staging;
    unsigned int i, all = 255u, force = xpp_osd_publish_force_opaque ? 255u : 0u;
    for (i = 0; i < XPP_OSD_PUBLISH_WIDTH * XPP_OSD_PUBLISH_HEIGHT; ++i) {
        unsigned int word = __builtin_bswap32(pixels[i]) | force;
        all &= word;
        pixels[i] = word;
    }
    xpp_osd_publish_opaque = all == 255u;
}

void xpp_osd_publish_set_opaque_frames(unsigned int opaque)
{
    __atomic_store_n(&xpp_osd_publish_force_opaque, opaque != 0, __ATOMIC_RELAXED);
}

void xpp_osd_publish_set_live_image(unsigned int shown)
{
    __atomic_store_n(&xpp_osd_publish_live_image, shown != 0, __ATOMIC_RELAXED);
}

/* The producer writes the stock pixel order itself, every pixel opaque unless the page shows the
 * live image: no convert pass over the frame at commit. */
int xpp_osd_publish_begin_stock_opaque(unsigned int **words)
{
    unsigned int live;
    if (!words) return XPP_OSD_PUBLISH_ARGUMENT;
    if (!__atomic_load_n(&xpp_osd_publish_force_opaque, __ATOMIC_RELAXED)) return XPP_OSD_PUBLISH_MODE;
    if (!xpp_osd_publish_try_lock()) return XPP_OSD_PUBLISH_BUSY;
    if (xpp_osd_publish_writer_open) {
        xpp_osd_publish_unlock();
        return XPP_OSD_PUBLISH_STATE;
    }
    live = __atomic_load_n(&xpp_osd_publish_live_image, __ATOMIC_RELAXED);
    /* Rows the page left alone hold the other kind of alpha. */
    if (live != xpp_osd_publish_live_frame) xpp_osd_publish_note_damage_all();
    xpp_osd_publish_live_frame = live;
    xpp_gl_lazy_backing_keep_alpha(live);
    xpp_osd_publish_writer_open = 1;
    xpp_osd_publish_writer_stock_order = 1;
    *words = xpp_osd_publish_lazy_stub;
    xpp_osd_publish_stamp(0);
    return XPP_OSD_PUBLISH_OK;
}

int xpp_osd_publish_commit(void)
{
    unsigned int sequence;
    if (!xpp_osd_publish_writer_open) return XPP_OSD_PUBLISH_STATE;
    xpp_osd_publish_stamp(1);
    sequence = ++xpp_osd_publish_next_sequence;
    if (!sequence) sequence = ++xpp_osd_publish_next_sequence;
    xpp_osd_publish_lazy = xpp_osd_publish_writer_stock_order;
    if (xpp_osd_publish_writer_stock_order) xpp_osd_publish_opaque = 1;
    else xpp_osd_publish_convert_staging();
    xpp_osd_publish_writer_stock_order = 0;
    xpp_osd_publish_barrier();
    __atomic_store_n(&xpp_osd_publish_published_record, sequence, __ATOMIC_RELEASE);
    xpp_osd_publish_writer_open = 0;
    xpp_osd_publish_unlock();
    return XPP_OSD_PUBLISH_OK;
}

int xpp_osd_publish_cancel(void)
{
    if (!xpp_osd_publish_writer_open) return XPP_OSD_PUBLISH_STATE;
    __atomic_store_n(&xpp_osd_publish_published_record, 0, __ATOMIC_RELAXED);
    xpp_osd_publish_barrier();
    xpp_osd_publish_lazy = 0;
    xpp_gl_lazy_backing_clear();
    xpp_osd_publish_writer_stock_order = 0;
    xpp_osd_publish_writer_open = 0;
    xpp_osd_publish_unlock();
    return XPP_OSD_PUBLISH_OK;
}

/* A recheck is recognizable: the published sequence is already painted and not yet acknowledged.
 * Genuine requests (frame commit, activation) come before the paint of that sequence. */
static int xpp_osd_publish_recheck_covered(void)
{
    unsigned int sequence = xpp_osd_publish_published_sequence();
    if (!sequence || xpp_osd_publish_copied_sequence() != sequence ||
        xpp_osd_publish_acknowledged_sequence() == sequence ||
        !xpp_osd_publish_xp4_replaces_pixmap()) return 0;
    return xpp_osd_publish_recheck_answered(sequence);
}

int xpp_osd_publish_request_redraw(void)
{
    unsigned int expected = 0;
    if (!xpp_osd_publish_mode_supported((unsigned int)ui_mode)) {
        ++xpp_osd_publish_redraw_counts_record[2];
        return XPP_OSD_PUBLISH_MODE;
    }
    /* The scanout has the frame and reports the refresh that shows it: a stock pass would add nothing. */
    if (XP4_GL_SCANOUT_FRAMES && xpp_osd_publish_scanout_reports_refresh()) return XPP_OSD_PUBLISH_OK;
    if (xpp_osd_publish_recheck_covered()) return XPP_OSD_PUBLISH_COALESCED;
    if (!__atomic_compare_exchange_n(&xpp_osd_publish_redraw_pending, &expected, 1,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        ++xpp_osd_publish_redraw_counts_record[1];
        return XPP_OSD_PUBLISH_COALESCED;
    }
    ++xpp_osd_publish_redraw_counts_record[0];
    xpp_osd_publish_target_request_redraw();
    return XPP_OSD_PUBLISH_OK;
}

void xpp_osd_publish_redraw_complete(void)
{
    __atomic_store_n(&xpp_osd_publish_redraw_pending, 0, __ATOMIC_RELEASE);
}

FM_EVENT_DEFINE(FM_ModPageChanged);

/* UI task, as the producer's begin and commit. Deactivating drops the published frame at once, also
 * while a pass of stock's is still copying it: its backing is gone with this call, so a sequence left
 * published could never be copied, and the next activation waited for it instead of drawing (X-S10
 * 3.11: the Focal page was open, took its keys and stayed invisible). The staging block is freed once
 * no pass is reading it; a pass that holds the lock keeps it until the next call. */
void xpp_osd_publish_set_active(unsigned int active)
{
    if (active) {
        __atomic_store_n(&xpp_osd_publish_unpublished_redraws, 0, __ATOMIC_RELAXED);
    } else {
        __atomic_store_n(&xpp_osd_publish_force_opaque, 0, __ATOMIC_RELAXED);
        xpp_osd_publish_set_live_image(0);
        /* Before the session (and its texture) is destroyed: the painter reads only a recorded
         * backing, and a paint in flight holds the EGL lock the destroy waits for. */
        xpp_gl_lazy_backing_clear();
        /* The published frame goes with its backing, even while a pass holds the lock below: a
         * sequence left published is never copied again, and the next show waits for its
         * acknowledgement forever (Q closed during a custom setting recall's frame and reopened
         * kept that frame on screen and drew nothing more). */
        __atomic_store_n(&xpp_osd_publish_published_record, 0, __ATOMIC_RELEASE);
    }
    xpp_osd_publish_scanout_activate(active);
    xpp_osd_publish_paint_invalidate();
    if (__atomic_exchange_n(&xpp_osd_publish_active_record, active != 0, __ATOMIC_ACQ_REL) != (active != 0))
        FM_ModPageChanged_emit(&(struct FM_ModPageChanged){active != 0});
    /* A pending pass can already hold the old pixmap contents. Start the next redraw request
     * fresh across show and hide. Inactive passes do not clear the pending flag in the painter. */
    xpp_osd_publish_redraw_complete();
    /* In stills REC with no menu stock never presents, and the producer's first frame (held by
     * the renderer until an output pass) is drawn only by a present: force one. The call is
     * disp_osd_present_request, which posts a message to the graphic task. */
    if (active) {
        (void)xpp_osd_publish_request_redraw();
        return;
    }
    __atomic_store_n(&xpp_osd_publish_published_record, 0, __ATOMIC_RELAXED);
    if (!xpp_osd_publish_try_lock()) return;
    if (!xpp_osd_publish_writer_open) {
        xpp_osd_publish_lazy = 0;
        if (xpp_osd_publish_staging) {
            x70_free(xpp_osd_publish_staging);
            xpp_osd_publish_staging = 0;
        }
    }
    xpp_osd_publish_unlock();
}

unsigned int xpp_osd_publish_is_active(void)
{
    return __atomic_load_n(&xpp_osd_publish_active_record, __ATOMIC_ACQUIRE);
}

unsigned int xpp_osd_publish_published_sequence(void)
{
    return __atomic_load_n(&xpp_osd_publish_published_record, __ATOMIC_ACQUIRE);
}

unsigned int xpp_osd_publish_copied_sequence(void)
{
    return __atomic_load_n(&xpp_osd_publish_copied_record, __ATOMIC_ACQUIRE);
}

void xpp_osd_publish_set_output_observer(xpp_osd_publish_output_observer observer)
{
    __atomic_store_n(&xpp_osd_publish_observer, observer, __ATOMIC_RELEASE);
}

void xpp_osd_publish_output_observed(unsigned int mode)
{
    xpp_osd_publish_output_observer observer;
    if (!xpp_osd_publish_mode_supported(mode)) return;
    observer = __atomic_load_n(&xpp_osd_publish_observer, __ATOMIC_ACQUIRE);
    if (observer) observer(mode, xpp_osd_publish_copied_sequence(),
        __atomic_load_n(&xpp_osd_publish_output_calls_record, __ATOMIC_RELAXED),
        __atomic_load_n(&xpp_osd_publish_copy_count_record, __ATOMIC_RELAXED));
}

void xpp_osd_publish_copy_words(unsigned int *to, const unsigned int *from, unsigned int count)
{
    /* Whole frames and rows only: a multiple of four words. */
    for (; count; count -= 4, to += 4, from += 4) {
        unsigned int a = from[0], b = from[1], c = from[2], d = from[3];
        to[0] = a; to[1] = b; to[2] = c; to[3] = d;
    }
}


/* An opaque frame replaces the pixmap: one to one on the rear screen, and on the viewfinder the
 * 720x480 layout stretched (nearest) over it, column c from layout column c * 9 / 16 and row r
 * from layout row r / 2 at the X-T3's 1280x960 (stretch.c for a frame of the layout's shape), the
 * mapping of x70_osd_blit_stock_order. The frame is the recorded
 * texture backing, detiled one row at a time. Returns 0 when the pixmap does not fit the frame. */
static int xpp_osd_publish_replace(unsigned int display, unsigned int lazy,
                                   const unsigned int *missing, unsigned int *rows_copied,
                                   unsigned int *cleaned)
{
    unsigned int *pixels = x70_osd_frame_pixels();
    unsigned int width = x70_osd_frame_width(), height = x70_osd_frame_height(), x, y;
    unsigned int stride = x70_osd_frame_stride_pixels();
    if (stride < width) stride = width;
    if (!pixels) return 0;
    if (xpp_osd_publish_scanout_replace(display, lazy, pixels, width, height, stride)) {
        *rows_copied = height;
        *cleaned = 0;
        return 1;
    }
    if (display == XP4_LCD_DISPLAY) {
        if (width == 900u && height == 600u) {
            unsigned int sy, dy = 0;
            for (sy = 0; sy < XPP_OSD_PUBLISH_HEIGHT; ++sy) {
                const unsigned int *src = xpp_osd_publish_row;
                unsigned int *line = pixels + dy * stride;
                int dup = (sy & 3u) == 1u;
                unsigned int *twin = dup ? (line + stride) : 0;
                if (lazy) xpp_gl_lazy_backing_row(sy, xpp_osd_publish_row);
                else src = (const unsigned int *)xpp_osd_publish_staging + sy * XPP_OSD_PUBLISH_WIDTH;
                for (x = 0; x + 5u <= width; x += 5u, src += 4u, line += 5u) {
                    unsigned int s0 = src[0], s1 = src[1], s2 = src[2], s3 = src[3];
                    line[0] = s0; line[1] = s1; line[2] = s1; line[3] = s2; line[4] = s3;
                    if (twin) {
                        twin[0] = s0; twin[1] = s1; twin[2] = s1; twin[3] = s2; twin[4] = s3;
                        twin += 5u;
                    }
                }
                dy += dup ? 2u : 1u;
            }
            *rows_copied = height;
            *cleaned = 0;
            return 1;
        }
        if (width != XPP_OSD_PUBLISH_WIDTH || height != XPP_OSD_PUBLISH_HEIGHT) return 0;
        if (lazy) {
            /* missing is null for a full copy; else only the bands the frames since changed,
             * each run of them cleaned from the cache as whole rows. */
            unsigned int band, rows = 0, run = 0, run_start = 0;
            for (band = 0; band <= XP4_BANDS; ++band) {
                int copy = band < XP4_BANDS &&
                    (!missing || ((missing[band >> 5] >> (band & 31u)) & 1u));
                if (copy) {
                    if (!run) run_start = band;
                    ++run;
                    for (y = band * XP4_BAND_ROWS; y < (band + 1u) * XP4_BAND_ROWS; ++y)
                        xpp_gl_lazy_backing_row(y, pixels + y * width);
                    rows += XP4_BAND_ROWS;
                } else if (run) {
                    xpp_cache_clean_va(pixels + run_start * XP4_BAND_ROWS * width,
                                       run * XP4_BAND_ROWS * width * 4u);
                    run = 0;
                }
            }
            *rows_copied = rows;
            *cleaned = 1;
        } else {
            xpp_osd_publish_copy_words(pixels, (const unsigned int *)xpp_osd_publish_staging,
                                       width * height);
            *rows_copied = height;
        }
        return 1;
    }
    if (xpp_osd_publish_stretch_viewfinder(lazy, pixels, width, height, stride)) return 1;
    if (width % 16u || height < 2u) return 0;
    /* Columns repeat every 16 output pixels from 9 source pixels (source 0,0,1,1,2,2,3,3,4,5,5,
     * 6,6,7,7,8). Each source row is expanded once and written to both output rows. */
    for (y = 0; y + 1 < height && (y >> 1) < XPP_OSD_PUBLISH_HEIGHT; y += 2) {
        unsigned int *line = pixels + y * stride, *twin = line + stride;
        const unsigned int *src = xpp_osd_publish_row;
        if (width / 16u * 9u > XPP_OSD_PUBLISH_WIDTH) return 0;
        if (lazy) xpp_gl_lazy_backing_row(y >> 1, xpp_osd_publish_row);
        else src = (const unsigned int *)xpp_osd_publish_staging + (y >> 1) * XPP_OSD_PUBLISH_WIDTH;
        for (x = 0; x + 16 <= width; x += 16, src += 9, line += 16, twin += 16) {
            unsigned int s0 = src[0], s1 = src[1], s2 = src[2], s3 = src[3], s4 = src[4],
                         s5 = src[5], s6 = src[6], s7 = src[7], s8 = src[8];
            line[0] = twin[0] = s0; line[1] = twin[1] = s0;
            line[2] = twin[2] = s1; line[3] = twin[3] = s1;
            line[4] = twin[4] = s2; line[5] = twin[5] = s2;
            line[6] = twin[6] = s3; line[7] = twin[7] = s3;
            line[8] = twin[8] = s4;
            line[9] = twin[9] = s5; line[10] = twin[10] = s5;
            line[11] = twin[11] = s6; line[12] = twin[12] = s6;
            line[13] = twin[13] = s7; line[14] = twin[14] = s7;
            line[15] = twin[15] = s8;
        }
    }
    return 1;
}

/* The painter run by lib/menu/screen-overlays inside the stock present, on every present of
 * the rear screen and the viewfinder. The viewfinder frame takes the 720x480 layout stretched
 * over it, as the stock menu does. The stock present rewrites the pixmap each time, so the
 * frame is blitted on every present. */
static void xpp_osd_publish_paint(void)
{
    unsigned int mode = (unsigned int)ui_mode, key, generation, sequence, count;
    unsigned int display, words, lazy, painted;
    /* Inactive publisher: no work at all in the stock present. */
    if (!__atomic_load_n(&xpp_osd_publish_active_record, __ATOMIC_ACQUIRE)) return;
    display = x70_osd_frame_display();
    if (!x70_osd_frame_active() || !xpp_osd_publish_mode_supported(mode)) return;
    xpp_osd_publish_stamp(2);
    xpp_osd_publish_redraw_complete();
    key = xpp_osd_publish_xp4_output_key();
    generation = xpp_osd_publish_output_handoff_observe(mode, key);
    __atomic_store_n(&xpp_osd_publish_output_calls_record,
        __atomic_load_n(&xpp_osd_publish_output_calls_record, __ATOMIC_RELAXED) + 1u,
        __ATOMIC_RELAXED);
    xpp_osd_publish_last_skip_record = 1;
    if (!xpp_osd_publish_is_active()) { ++xpp_osd_publish_skip_counts_record[1]; goto done; }
    xpp_osd_publish_last_skip_record = 2;
    if (display != XP4_LCD_DISPLAY && display != XP4_EVF_DISPLAY) {
        ++xpp_osd_publish_skip_counts_record[4];
        goto done;
    }
    if (XP4_GL_SCANOUT_FRAMES && xpp_osd_publish_scanout_takes(x70_osd_frame_width(), x70_osd_frame_height())) {
        ++xpp_osd_publish_skip_counts_record[5];
        goto done;
    }
    xpp_osd_publish_last_skip_record = 3;
    if (!xpp_osd_publish_try_lock()) { ++xpp_osd_publish_skip_counts_record[3]; goto done; }
    sequence = xpp_osd_publish_published_sequence();
    xpp_osd_publish_last_skip_record = 4;
    /* A lazy frame needs the recorded backing, a staged one the staging block; with neither,
     * nothing is painted. */
    lazy = xpp_osd_publish_lazy;
    if (!sequence || !xpp_osd_publish_is_active() ||
        (lazy ? !xpp_gl_lazy_backing_recorded() : !xpp_osd_publish_staging)) {
        ++xpp_osd_publish_skip_counts_record[2];
        xpp_osd_publish_unlock();
        goto done;
    }
    xpp_osd_publish_last_skip_record = 0;
    ++xpp_osd_publish_skip_counts_record[0];
    if (display == XP4_EVF_DISPLAY || x70_osd_frame_width() != XPP_OSD_PUBLISH_WIDTH || x70_osd_frame_height() != XPP_OSD_PUBLISH_HEIGHT)
        x70_osd_frame_layout(XPP_OSD_PUBLISH_WIDTH, XPP_OSD_PUBLISH_HEIGHT);
    {
        unsigned int s = x70_osd_frame_stride_pixels();
        if (s < x70_osd_frame_width()) s = x70_osd_frame_width();
        words = s * x70_osd_frame_height();
    }
    if (xpp_osd_publish_opaque &&
        xpp_osd_publish_painted_already(x70_osd_frame_pixels(), words, sequence)) {
        /* The replaced pixmap already holds this sequence; the records below still run. */
        ++xpp_osd_publish_paint_skipped_record;
    } else {
        unsigned int missing[2], rows = XPP_OSD_PUBLISH_HEIGHT, cleaned = 0, partial = 0;
        painted = 1;
        if (xpp_osd_publish_opaque ||
            (display == XP4_LCD_DISPLAY && x70_osd_frame_width() == 900u &&
             x70_osd_frame_height() == 600u)) {
            /* Only a lazy rear-screen frame in the pixmap this one last painted needs just the
             * bands changed since; any other case copies every row. */
            partial = xpp_osd_publish_opaque && lazy && display == XP4_LCD_DISPLAY &&
                x70_osd_frame_width() == XPP_OSD_PUBLISH_WIDTH &&
                x70_osd_frame_height() == XPP_OSD_PUBLISH_HEIGHT &&
                xpp_osd_publish_missing_bands(x70_osd_frame_pixels(), words, display, missing);
            painted = xpp_osd_publish_replace(display, lazy, partial ? missing : 0, &rows,
                                              &cleaned);
        } else
            (void)x70_osd_blit_stock_order(0, 0, (const unsigned int *)xpp_osd_publish_staging,
                                           XPP_OSD_PUBLISH_WIDTH, XPP_OSD_PUBLISH_HEIGHT);
        xpp_osd_publish_stamp(3);
        /* The display scans DRAM: write the frame back by address, not by the whole-cache walk. */
        if (painted && !cleaned) xpp_cache_clean_va(x70_osd_frame_pixels(), words * 4u);
        if (painted) {
            xpp_osd_publish_paint_rows_record[0] = rows;
            xpp_osd_publish_paint_rows_record[1] = rows / XP4_BAND_ROWS;
            ++xpp_osd_publish_paint_rows_record[partial ? 3 : 2];
        }
        xpp_osd_publish_stamp(4);
        if (painted && xpp_osd_publish_opaque)
            xpp_osd_publish_painted_record(x70_osd_frame_pixels(), words, sequence, display);
    }
    xpp_osd_publish_barrier();
    xpp_osd_publish_output_handoff_on_copy(mode, sequence, key, generation);
    xpp_osd_publish_scanout_copied(mode, key);
    __atomic_store_n(&xpp_osd_publish_copied_buffer_record, display, __ATOMIC_RELAXED);
    count = __atomic_load_n(&xpp_osd_publish_copy_count_record, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&xpp_osd_publish_copy_count_record, count, __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_copied_record, sequence, __ATOMIC_RELEASE);
    xpp_osd_publish_unlock();
done:
    xpp_osd_publish_output_observed(mode);
    /* A producer that defers its first frame until an output pass may only publish after this
     * one; until something is published, ask stock for another present, a bounded number of
     * times per activation. The request follows each present, never a timer. */
    if (!xpp_osd_publish_published_sequence() && xpp_osd_publish_is_active() &&
        __atomic_load_n(&xpp_osd_publish_unpublished_redraws, __ATOMIC_RELAXED) <
            XP4_UNPUBLISHED_REDRAW_LIMIT) {
        __atomic_fetch_add(&xpp_osd_publish_unpublished_redraws, 1u, __ATOMIC_RELAXED);
        (void)xpp_osd_publish_request_redraw();
    }
}

/* The GPU surface copy of the session's pixmap surface (xpp-gl-session/xt3-511). */
extern int xpp_gl_pixmap_export(unsigned int display, const unsigned int *target);

/* Called inside stock's OSD pass, in place of its eglCopyBuffers, while an opaque lazy Focal frame
 * replaces the pixmap. When `target` is the 720x480 rear-screen pixmap and stock's own GPU copy
 * of the session surface into it finished, the pixmap holds the whole frame: it is recorded as
 * painted for the published sequence, so the painter below neither detiles nor cleans it. The
 * copy is finished before this returns, so a painter that does write the pixmap (the viewfinder,
 * a non-opaque frame, a later sequence) never races a queued one. A failed copy is counted in
 * xpp_gl_gpu_export_record and the frame is still recorded as handled: the painter does not
 * repaint it, so the pixmap keeps its previous content. The publish lock keeps the sequence,
 * the lazy record and the surface content consistent with the commit. */
void xpp_osd_publish_xp4_gpu_export(unsigned int display, const unsigned int *target)
{
    unsigned int sequence, words = XPP_OSD_PUBLISH_WIDTH * XPP_OSD_PUBLISH_HEIGHT;
    const unsigned int *pixels;
    if (!xpp_osd_publish_xp4_replaces_pixmap() || !target ||
        target[0] != XPP_OSD_PUBLISH_WIDTH || target[1] != XPP_OSD_PUBLISH_HEIGHT) return;
    pixels = (const unsigned int *)target[7];
    if (!pixels || !xpp_osd_publish_try_lock()) return;
    sequence = xpp_osd_publish_published_sequence();
    if (sequence && xpp_osd_publish_is_active() && xpp_osd_publish_lazy && xpp_osd_publish_opaque &&
        xpp_gl_lazy_backing_recorded() &&
        !xpp_osd_publish_painted_already(pixels, words, sequence)) {
        (void)xpp_gl_pixmap_export(display, target);
        xpp_osd_publish_painted_record(pixels, words, sequence, XP4_LCD_DISPLAY);
    }
    xpp_osd_publish_unlock();
}

unsigned int xpp_osd_publish_xp4_replaces_pixmap(void)
{
    return __atomic_load_n(&xpp_osd_publish_force_opaque, __ATOMIC_RELAXED) &&
           __atomic_load_n(&xpp_osd_publish_active_record, __ATOMIC_ACQUIRE) &&
           __atomic_load_n(&xpp_osd_publish_published_record, __ATOMIC_RELAXED);
}

/* A foreground painter: while Focal output is active the stock layer hides the passive overlays
 * (the FujiMod build information) that would overlap the page, and runs only this painter. */
static int xpp_osd_publish_visible(void)
{
    return __atomic_load_n(&xpp_osd_publish_active_record, __ATOMIC_ACQUIRE) &&
           xpp_osd_publish_mode_supported((unsigned int)ui_mode);
}



static void xpp_osd_publish_register(void)
{
    (void)x70_screen_overlay_register_foreground(xpp_osd_publish_paint, xpp_osd_publish_visible);
}
FM_ON(FM_BootScreenOn, xpp_osd_publish_register);
