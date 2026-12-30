/* lib/xpp-osd-publish scanout on the X-T4 2.12: a private 900x600 framebuffer the LCDC scans.
 *
 * The X-T4 renders Focal frames natively at 900x600 (XP4_GL_FRAME_WIDTH x XP4_GL_FRAME_HEIGHT).
 * Its rear screen takes the detiled rows 1:1, its 1280x960 viewfinder a clean 45:64 x 5:8 scale,
 * and lib/menu/screen-overlays/xt4-212 programs the LCDC to scan the buffer this file keeps
 * (xpp_osd_publish_xt4_surface). The X-T3 family scans stock's own pixmap (scanout_pixmap.c). */
#include <string.h>
#include "x70mod.h"
#include "xpp_osd_publish.h"
#include "xpp_cache_va.h"
#include "../publish_internal.h"
#include "xp4_internal.h"
#include "frame_window_xt4_212.h"

extern volatile unsigned char ui_mode;
extern int dispatch_get_milliseconds(int *milliseconds);

#define XT4_LCD_WIDTH 900u
#define XT4_LCD_HEIGHT 600u
#define XT4_LCD_STRIDE 912u
#define XT4_LCD_WORDS (XT4_LCD_STRIDE * XT4_LCD_HEIGHT)
#define XT4_BANDS (XT4_LCD_HEIGHT / XP4_BAND_ROWS) /* 600 / 8 = 75 bands */
static unsigned int xt4_focal_fb_valid[2];
/* The GPU writes a buffer and the controller reads it, both past the processor's cache, so a frame needs no
 * cache work of its own: 2 MB line by line is milliseconds. Two things do:
 * - lines the processor wrote, which could be written back over the GPU's pixels: stock's, from when it had the
 *   window, and those of a frame painted here;
 * - lines older than the GPU's pixels, before the processor reads or writes the buffer. */
static unsigned int xt4_written[2] = {1u, 1u}, xt4_stale[2], xt4_window_seen;
static unsigned int xt4_focal_fb_missing[2][3];
static unsigned char xt4_focal_fb_solid[2]; /* the frame in it covers the live image */
static unsigned int xt4_focal_fb_x0[2] = {XT4_LCD_WIDTH, XT4_LCD_WIDTH};
static unsigned int xt4_focal_fb_x1[2];
static unsigned int xt4_focal_front;
static unsigned int xt4_focal_front_seq;
static unsigned int xt4_closing_hold_ticks;
enum { XT4_HANDOFF_HOLD = 6 };
extern volatile unsigned char FM_FocalHostXp4_stockOwnsDisplay __attribute__((weak)); /* lib/focal-host */

/* The display's side, written by the programming of an LCD controller (xpp_osd_publish_xt4_surface)
 * and by nothing else. Stock programs a controller once a refresh, from an interrupt, 0.8 ms before
 * the refresh that shows it (1.2 ms on the viewfinder); its registers change at that boundary. */
static unsigned int xt4_rear_ms, xt4_viewfinder_ms; /* the last programming with a Focal page, by screen */
static unsigned int xt4_closed_ms; /* the last programming of either screen without one */
static unsigned int xt4_scanned_seq;                /* the frame whose buffer the controller has */
static unsigned int xt4_scanned_ms;                 /* since then */
/* The frame whose next programming calls the output observer, 0: none; and when that was asked for. */
static unsigned int xt4_report_seq, xt4_report_ms;

/* 1 + the buffer that holds the whole frame about to be committed, written by the GPU; 0: none. */
static unsigned int xt4_rendered_buffer, xt4_rendered_live;
/* Copies the GPU refused in a row. A page that reaches the limit is the CPU's until the next opens. */
#define XT4_REFUSALS_MAX 8u
static unsigned int xt4_refusals;

/* A screen programmed within this time is running: over three refreshes at 60 Hz, and one at 24. */
#define XT4_RUNS_MS 60u
/* The controller has left the other buffer this long after it was given the front one: the 1.2 ms
 * above, on a clock that counts whole milliseconds. */
#define XT4_LEAVES_MS 3u
/* A frame waits at most this many 10 ms ticks for that. */
#define XT4_LEAVE_TICKS 5u
/* A report this late is not coming. */
#define XT4_OVERDUE_MS 150u

static unsigned int xt4_ms(void)
{
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    return (unsigned int)milliseconds;
}

/* Stamps a programming, from its interrupt. Stock's clock is a 10 ms tick count plus the tick timer's
 * position. In an interrupt that holds the tick's own back it reads 10 ms low just after the timer
 * wrapped, so with a last digit of 0. Such a reading is taken as it is only a refresh after the one
 * before; otherwise it counts as the later time, which can only make a frame wait longer. */
static unsigned int xt4_stamp(unsigned int *programmed_ms)
{
    unsigned int now = xt4_ms(), since = now - __atomic_load_n(programmed_ms, __ATOMIC_RELAXED);
    if (now % 10u == 0 && since != 16u && since != 17u) now += 10u;
    __atomic_store_n(programmed_ms, now, __ATOMIC_RELAXED);
    return now;
}

/* Signed: a stamp may be up to 10 ms ahead. */
static int xt4_runs(const unsigned int *programmed_ms, unsigned int now)
{
    unsigned int then = __atomic_load_n(programmed_ms, __ATOMIC_RELAXED);
    return then && (int)(now - then) < (int)XT4_RUNS_MS;
}

static void xt4_note_bands(unsigned int first, unsigned int last)
{
    unsigned int b;
    for (b = first; b <= last && b < XT4_BANDS; ++b) {
        xt4_focal_fb_missing[0][b >> 5] |= 1u << (b & 31u);
        xt4_focal_fb_missing[1][b >> 5] |= 1u << (b & 31u);
    }
}

void xpp_osd_publish_scanout_note_rows(unsigned int top, unsigned int bottom)
{
    unsigned int ptop = (top * 5u) / 4u;
    unsigned int pbot = (bottom * 5u + 3u) / 4u;
    if (pbot > XT4_LCD_HEIGHT) pbot = XT4_LCD_HEIGHT;
    if (pbot > ptop)
        xt4_note_bands(ptop / XP4_BAND_ROWS, (pbot - 1u) / XP4_BAND_ROWS);
}

void xpp_osd_publish_scanout_note_columns(unsigned int left, unsigned int right)
{
    unsigned int pleft = ((left * 5u) / 4u) & ~7u;
    unsigned int pright = (((right * 5u + 3u) / 4u) + 3u) & ~3u;
    if (pright > XT4_LCD_WIDTH) pright = XT4_LCD_WIDTH;
    if (pright > pleft) {
        if (pleft < xt4_focal_fb_x0[0]) xt4_focal_fb_x0[0] = pleft;
        if (pleft < xt4_focal_fb_x0[1]) xt4_focal_fb_x0[1] = pleft;
        if (pright > xt4_focal_fb_x1[0]) xt4_focal_fb_x1[0] = pright;
        if (pright > xt4_focal_fb_x1[1]) xt4_focal_fb_x1[1] = pright;
    }
}

void xpp_osd_publish_scanout_invalidate(void)
{
    xt4_focal_fb_valid[0] = 0;
    xt4_focal_fb_valid[1] = 0;
    xt4_focal_fb_x0[0] = XT4_LCD_WIDTH;
    xt4_focal_fb_x0[1] = XT4_LCD_WIDTH;
    xt4_focal_fb_x1[0] = 0;
    xt4_focal_fb_x1[1] = 0;
}

void xpp_osd_publish_scanout_activate(unsigned int active)
{
    __atomic_store_n(&xt4_report_seq, 0u, __ATOMIC_RELEASE);
    xt4_rendered_buffer = 0;
    xt4_refusals = 0;
    if (active) {
        xt4_closing_hold_ticks = 0;
        /* Stock may have used the window while the page was closed. */
        xpp_osd_publish_scanout_invalidate();
        xt4_written[0] = xt4_written[1] = 1u;
    }
    /* The last frame stays up only while the page gives the screen to a page of stock's, which takes a while to draw:
     * the live image would show in between. Back to shooting, stock's surface already holds the picture that stays, and
     * the hold only made closing 0.1 s slower (emulator, every programming compared, 2026-12-25). */
    else if (xt4_focal_front_seq != 0)
        xt4_closing_hold_ticks = &FM_FocalHostXp4_stockOwnsDisplay && FM_FocalHostXp4_stockOwnsDisplay ? XT4_HANDOFF_HOLD : 0u;
}

int xpp_osd_publish_scanout_replace(unsigned int display, unsigned int lazy, unsigned int *pixels,
                                    unsigned int width, unsigned int height, unsigned int stride)
{
    unsigned int y;
    if (display == XP4_LCD_DISPLAY) {
        if (width != XT4_LCD_WIDTH || height != XT4_LCD_HEIGHT) return 0;
        /* The rear screen is programmed at the native render size, so the detiled lazy
         * rows land 1:1 without any 720x480 expansion. */
        if (lazy) {
            for (y = 0; y < height; ++y)
                xpp_gl_lazy_backing_row(y, pixels + y * stride);
            return 1;
        }
        return 0;
    }
    /* The viewfinder is programmed at 1280x960 while the focal UI renders natively at 900x600. */
    return lazy && xpp_osd_publish_stretch_viewfinder(1u, pixels, width, height, stride);
}

/* X-T4 stock VGLIB does not fire commit/shown callbacks for Focal frames; acknowledge here so
 * EVF frames do not stall xpp_gl_acknowledge() for FM_ACK_WAIT_STEPS. */
void xpp_osd_publish_scanout_copied(unsigned int mode, unsigned int key)
{
    xpp_osd_publish_on_frame_commit(mode, key);
    xpp_osd_publish_on_frame_shown(mode, key);
}

/* Private 900x600 (stride 912) double-buffer in the frame window, which stock's picture pools
 * leave alone while xpp_osd_publish_xt4_window_ours() (frame_window_xt4_212.c). Stock's GPU/2D OSD
 * compositor continues drawing into stock's own 0x4f4d000/0x53fd000 surfaces on X-T4, so painting
 * into stock's buffers raced scanout and flickered. Here each new Focal sequence is stretched into
 * the off-screen back buffer and D-cache cleaned BEFORE LCDC1 is programmed to scan it; idle
 * frames do zero work and stock can never touch our buffers. */
#ifndef XT4_FRAME_BUFFERS /* the host check substitutes these */
#define XT4_FRAME_BUFFERS ((unsigned int (*)[XT4_LCD_WORDS])XT4_FRAME_WINDOW)
#define XT4_BUFFER_ADDRESS(buffer) ((unsigned int)xt4_focal_fb[buffer])
extern unsigned int _tx_thread_sleep(unsigned long ticks);
#endif
#define xt4_focal_fb XT4_FRAME_BUFFERS
_Static_assert(2u * XT4_LCD_WORDS * 4u <= XT4_FRAME_WINDOW_BYTES, "both frame buffers fit the window");
_Static_assert(XP4_GL_PIXMAP_WIDTH == XT4_LCD_STRIDE && XP4_GL_FRAME_HEIGHT == XT4_LCD_HEIGHT,
               "the GPU's copy is one frame buffer exactly");
_Static_assert((XT4_FRAME_WINDOW & 63u) == 0 && (XT4_LCD_WORDS * 4u & 63u) == 0,
               "no frame buffer shares a cache line");

/* What stock wrote while it had the window is in both buffers and in the cache. */
static void xt4_follow_window(void)
{
    const unsigned int given = xpp_osd_publish_xt4_window_given();
    if (given != xt4_window_seen) {
        xt4_window_seen = given;
        xt4_written[0] = xt4_written[1] = 1u;
        xt4_focal_fb_valid[0] = xt4_focal_fb_valid[1] = 0;
    }
}

/* What the processor wrote leaves the cache. */
static void xt4_write_back(unsigned int buffer)
{
    xt4_follow_window();
    if (xt4_written[buffer]) xpp_cache_clean_va(xt4_focal_fb[buffer], XT4_LCD_WORDS * 4u);
    xt4_written[buffer] = 0;
}

static void xt4_before_gpu(unsigned int buffer)
{
    xt4_write_back(buffer);
    xt4_stale[buffer] = 1u;
}

static void xt4_before_processor(unsigned int buffer)
{
    xt4_write_back(buffer);
    if (xt4_stale[buffer]) xpp_cache_invalidate_va(xt4_focal_fb[buffer], XT4_LCD_WORDS * 4u);
    xt4_stale[buffer] = 0;
}

int xpp_osd_publish_scanout_available(void) { return xpp_osd_publish_xt4_window_ours(); }

static void xpp_osd_publish_stretch_900x600(unsigned int *pixels, unsigned int stride, unsigned int lazy)
{
    unsigned int sy, dy = 0, x;
    /* The X-T4 backing is already 900x600 native: detile it 1:1 straight into the back buffer,
     * no 5:4 stretch needed. The stretch loop below remains for the staged (!lazy) fallback. */
    if (lazy) {
        for (sy = 0; sy < XT4_BANDS; ++sy)
            xpp_gl_lazy_backing_band(sy, pixels + sy * XP4_BAND_ROWS * stride, stride, 0, XT4_LCD_WIDTH);
        return;
    }
    for (sy = 0; sy < XPP_OSD_PUBLISH_HEIGHT; ++sy) {
        const unsigned int *src = xpp_osd_publish_row;
        unsigned int *line = pixels + dy * stride;
        int dup = (sy & 3u) == 1u;
        unsigned int *twin = dup ? (line + stride) : 0;
        if (lazy) xpp_gl_lazy_backing_row(sy, xpp_osd_publish_row);
        else src = (const unsigned int *)xpp_osd_publish_staging + sy * XPP_OSD_PUBLISH_WIDTH;
        for (x = 0; x + 5u <= XT4_LCD_WIDTH; x += 5u, src += 4u, line += 5u) {
            unsigned int s0 = src[0], s1 = src[1], s2 = src[2], s3 = src[3];
            line[0] = s0; line[1] = s1; line[2] = s1; line[3] = s2; line[4] = s3;
            if (twin) {
                twin[0] = s0; twin[1] = s1; twin[2] = s1; twin[3] = s2; twin[4] = s3;
                twin += 5u;
            }
        }
        dy += dup ? 2u : 1u;
    }
}

/* The controller no longer scans the buffer behind the front one. */
static int xt4_back_is_free(void)
{
    unsigned int front_seq = __atomic_load_n(&xt4_focal_front_seq, __ATOMIC_ACQUIRE), now;
    if (!front_seq) return 1; /* it scans neither */
    now = xt4_ms();
    if (__atomic_load_n(&xt4_scanned_seq, __ATOMIC_ACQUIRE) == front_seq)
        return (int)(now - xt4_scanned_ms) >= (int)XT4_LEAVES_MS;
    return !xt4_runs(&xt4_rear_ms, now) && !xt4_runs(&xt4_viewfinder_ms, now);
}

int xpp_osd_publish_scanout_ready(void) { return xt4_back_is_free(); }

/* The rows `buffer` lacks, as bands for the GPU's copy. 0: it takes the whole frame. */
#define XT4_COPY_BANDS 4u
#define XT4_COPY_ROWS_MIN 32u
/* Rows between two bands that are cheaper copied than left out, and what is as good as a whole frame. */
#define XT4_COPY_GAP 32u
#define XT4_COPY_WHOLE 480u
static unsigned int xt4_lacks(unsigned int buffer, unsigned int bands[XT4_COPY_BANDS][2])
{
    const unsigned int *m = xt4_focal_fb_missing[buffer];
    unsigned int band, count = 0, rows = 0, i;
    if (!xt4_focal_fb_valid[buffer]) return 0;
    for (band = 0; band < XT4_BANDS; ++band) {
        unsigned int top = band * XP4_BAND_ROWS, bottom = top + XP4_BAND_ROWS;
        if (!((m[band >> 5] >> (band & 31u)) & 1u)) continue;
        if (count && (count == XT4_COPY_BANDS || top <= bands[count - 1u][0] + bands[count - 1u][1] + XT4_COPY_GAP)) {
            if (bottom > bands[count - 1u][0] + bands[count - 1u][1])
                bands[count - 1u][1] = bottom - bands[count - 1u][0];
            continue;
        }
        if (top > XT4_LCD_HEIGHT - XT4_COPY_ROWS_MIN) top = XT4_LCD_HEIGHT - XT4_COPY_ROWS_MIN;
        bands[count][0] = top;
        bands[count++][1] = XT4_COPY_ROWS_MIN;
    }
    for (i = 0; i < count; ++i) rows += bands[i][1];
    return rows < XT4_COPY_WHOLE ? count : 0;
}

/* The drawn frame, its damage noted, before it is published: wait until the controller has left the back
 * buffer, then let the GPU copy into it the rows it lacks (the CPU needs 31 ms for a whole frame, the GPU
 * 7). The commit publishes the buffer. A page over the live image is copied with the alpha it was drawn with, any other solid.
 * A frame the GPU refuses is the CPU's, at the commit. 1: the GPU copied it and has nothing left to do.
 *
 * The copy cannot outlive this call (xpp_gl_pixmap_copy_frame), and the buffer is ours until then:
 * - a layout switch, which gives the memory to stock, waits for the publish lock held here
 *   (frame_window_xt4_212.c);
 * - a page is hidden and closed on this same task, so after the copy;
 * - the viewfinder scans these same two buffers. */
int xpp_osd_publish_scanout_render(void)
{
    const unsigned int live = __atomic_load_n(&xpp_osd_publish_live_image, __ATOMIC_RELAXED);
    unsigned int tick, back, *pixels, published, bands[XT4_COPY_BANDS][2], count;
    xt4_rendered_buffer = 0;
    for (tick = 0; tick < XT4_LEAVE_TICKS && !xt4_back_is_free(); ++tick) (void)_tx_thread_sleep(1);
    if (!__atomic_load_n(&xpp_osd_publish_force_opaque, __ATOMIC_RELAXED) ||
        xt4_refusals >= XT4_REFUSALS_MAX || !xpp_osd_publish_try_lock()) return 0;
    published = xpp_osd_publish_published_sequence();
    /* A published frame that no buffer holds yet is painted into the back buffer first. */
    if (xpp_osd_publish_is_active() && xpp_osd_publish_xt4_window_ours() &&
        (!published || published == xt4_focal_front_seq)) {
        back = xt4_focal_front ^ 1u;
        pixels = xt4_focal_fb[back];
        xt4_before_gpu(back);
        /* Another alpha than the last frame's is another whole frame. */
        count = live == xpp_osd_publish_live_frame ? xt4_lacks(back, bands) : 0;
        xt4_focal_fb_valid[back] = 0;
        if (xpp_gl_pixmap_copy_frame(pixels, live, bands, count)) {
            xt4_rendered_buffer = back + 1u;
            xt4_rendered_live = live;
            xt4_refusals = 0;
        } else ++xt4_refusals;
    }
    xpp_osd_publish_unlock();
    return xt4_rendered_buffer != 0;
}

static int xpp_osd_publish_xt4_prepare_locked(unsigned int mode, unsigned int sequence)
{
    unsigned int lazy = xpp_osd_publish_lazy, front = xt4_focal_front, back, key, generation, count;
    unsigned int rows = XT4_LCD_HEIGHT, partial = 0, rendered = xt4_rendered_buffer;
    if (!sequence || xt4_focal_front_seq == sequence) return 0;
    xt4_rendered_buffer = 0;
    if (!xpp_osd_publish_is_active() || !xpp_osd_publish_xt4_window_ours() ||
        (lazy ? !xpp_gl_lazy_backing_recorded() : !xpp_osd_publish_staging))
        return 0;
    back = front ^ 1u;
    xpp_osd_publish_stamp(2);
    xt4_follow_window();
    if (rendered == back + 1u && lazy && xt4_rendered_live == xpp_osd_publish_live_frame) {
        /* The GPU's copy is the whole frame, with the alpha the frame asks for. */
        xt4_focal_fb_valid[back] = 1u;
        xpp_osd_publish_stamp(3);
        xpp_osd_publish_stamp(4);
    } else if (lazy && (xt4_focal_fb_valid[back] || xt4_focal_fb_valid[front])) {
        unsigned int copied_front = !xt4_focal_fb_valid[back];
        unsigned int src_idx = copied_front ? front : back;
        unsigned int band, run = 0, run_start = 0, sy;
        unsigned int x0 = xt4_focal_fb_x0[src_idx];
        unsigned int x1 = xt4_focal_fb_x1[src_idx];
        const unsigned int *m = xt4_focal_fb_missing[src_idx];
        xt4_before_processor(back);
        xt4_written[back] = 1u;
        if (copied_front) {
            xt4_before_processor(front);
            memcpy(xt4_focal_fb[back], xt4_focal_fb[front], XT4_LCD_WORDS * 4u);
            xt4_focal_fb_valid[back] = 1u;
        }
        if (x0 >= x1 || x1 > XT4_LCD_WIDTH) {
            x0 = 0;
            x1 = XT4_LCD_WIDTH;
        }
        partial = 1;
        rows = 0;
        for (band = 0; band <= XT4_BANDS; ++band) {
            int copy = band < XT4_BANDS && ((m[band >> 5] >> (band & 31u)) & 1u);
            if (copy) {
                if (!run) run_start = band;
                ++run;
                xpp_gl_lazy_backing_band(band, xt4_focal_fb[back] + band * XP4_BAND_ROWS * XT4_LCD_STRIDE,
                                         XT4_LCD_STRIDE, x0, x1);
                if (!copied_front && (x0 != 0 || x1 != XT4_LCD_WIDTH))
                    for (sy = band * XP4_BAND_ROWS; sy < (band + 1u) * XP4_BAND_ROWS; ++sy)
                        xpp_cache_clean_va(xt4_focal_fb[back] + sy * XT4_LCD_STRIDE + x0, (x1 - x0) * 4u);
                rows += XP4_BAND_ROWS;
            } else if (run) {
                if (!copied_front && x0 == 0 && x1 == XT4_LCD_WIDTH)
                    xpp_cache_clean_va(xt4_focal_fb[back] + run_start * XP4_BAND_ROWS * XT4_LCD_STRIDE,
                                       run * XP4_BAND_ROWS * XT4_LCD_STRIDE * 4u);
                run = 0;
            }
        }
        if (copied_front)
            xpp_cache_clean_va(xt4_focal_fb[back], XT4_LCD_WORDS * 4u);
        xpp_osd_publish_stamp(3);
        xpp_osd_publish_barrier();
        xpp_osd_publish_stamp(4);
    } else {
        xt4_before_processor(back);
        xt4_written[back] = 1u;
        xpp_osd_publish_stretch_900x600(xt4_focal_fb[back], XT4_LCD_STRIDE, lazy);
        xpp_osd_publish_stamp(3);
        xpp_cache_clean_va(xt4_focal_fb[back], XT4_LCD_WORDS * 4u);
        xpp_osd_publish_barrier();
        xpp_osd_publish_stamp(4);
        xt4_focal_fb_valid[back] = lazy ? 1u : 0u;
    }
    xt4_focal_fb_missing[back][0] = 0;
    xt4_focal_fb_missing[back][1] = 0;
    xt4_focal_fb_missing[back][2] = 0;
    xt4_focal_fb_x0[back] = XT4_LCD_WIDTH;
    xt4_focal_fb_x1[back] = 0;
    xt4_focal_fb_solid[back] = lazy && xpp_osd_publish_force_opaque && !xpp_osd_publish_live_frame;
    __atomic_store_n(&xt4_focal_front, back, __ATOMIC_RELAXED);
    xpp_osd_publish_barrier();
    __atomic_store_n(&xt4_focal_front_seq, sequence, __ATOMIC_RELEASE);
    xpp_osd_publish_paint_rows_record[0] = rows;
    xpp_osd_publish_paint_rows_record[1] = rows / XP4_BAND_ROWS;
    ++xpp_osd_publish_paint_rows_record[partial ? 3 : 2];
    key = xpp_osd_publish_xp4_output_key();
    generation = xpp_osd_publish_output_handoff_observe(mode, key);
    xpp_osd_publish_output_handoff_on_copy(mode, sequence, key, generation);
    xpp_osd_publish_on_frame_commit(mode, key);
    xpp_osd_publish_on_frame_shown(mode, key);
    __atomic_store_n(&xpp_osd_publish_copied_buffer_record, XP4_LCD_DISPLAY, __ATOMIC_RELAXED);
    count = __atomic_load_n(&xpp_osd_publish_copy_count_record, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&xpp_osd_publish_copy_count_record, count, __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_copied_record, sequence, __ATOMIC_RELEASE);
    return 1;
}

/* From a commit or a redraw request on the UI task: the rear screen's next programming with this
 * frame reports it, where stock's OSD pass would do no more than that and hold the EGL lock for a
 * refresh. The viewfinder keeps the stock pass: only the rear screen has been measured. */
int xpp_osd_publish_scanout_reports_refresh(void)
{
    unsigned int now = xt4_ms(), sequence = xpp_osd_publish_published_sequence();
    /* A page that opens: until its first frame every programming calls the output observer
     * (xpp_osd_publish_xt4_surface), which is all a stock pass is asked for. The passes held the EGL
     * lock while the page wanted to draw that frame, 0.4 s in the emulator (2026-12-25). */
    if (!sequence)
        return xpp_osd_publish_is_active() &&
               (xt4_runs(&xt4_closed_ms, now) || xt4_runs(&xt4_rear_ms, now) || xt4_runs(&xt4_viewfinder_ms, now));
    if (!xpp_osd_publish_is_active() ||
        __atomic_load_n(&xt4_focal_front_seq, __ATOMIC_ACQUIRE) != sequence ||
        !xt4_runs(&xt4_rear_ms, now) || xt4_runs(&xt4_viewfinder_ms, now)) return 0;
    xt4_report_ms = now;
    __atomic_store_n(&xt4_report_seq, sequence, __ATOMIC_RELEASE);
    return 1;
}

int xpp_osd_publish_scanout_report_overdue(void)
{
    unsigned int sequence = __atomic_load_n(&xt4_report_seq, __ATOMIC_ACQUIRE);
    if (!sequence || xt4_ms() - xt4_report_ms < XT4_OVERDUE_MS) return 0;
    return __atomic_compare_exchange_n(&xt4_report_seq, &sequence, 0u, 0, __ATOMIC_ACQ_REL,
                                       __ATOMIC_RELAXED);
}

/* xpp-gl's commit of the frame `sequence`: the X-T4 paints it into the back buffer here, not at
 * the present, unless the GPU has. */
void xpp_osd_publish_commit_frame(unsigned int sequence)
{
    unsigned int mode = (unsigned int)ui_mode;
    int prepared;
    if (!sequence || !xpp_osd_publish_try_lock()) return;
    prepared = xpp_osd_publish_xt4_prepare_locked(mode, sequence);
    xpp_osd_publish_unlock();
    if (prepared && !xpp_osd_publish_scanout_reports_refresh()) xpp_osd_publish_output_observed(mode);
}

/* The controller is about to be given the buffer of the frame `sequence`. */
static void xt4_scans(unsigned int sequence, unsigned int programmed_ms)
{
    if (xt4_scanned_seq == sequence) return;
    xt4_scanned_ms = programmed_ms;
    __atomic_store_n(&xt4_scanned_seq, sequence, __ATOMIC_RELEASE);
}

/* An open page's current frame hides the live image: a screen that cannot show the frame yet must not show the live
 * image either. */
unsigned int xpp_osd_publish_xt4_solid(void)
{
    return __atomic_load_n(&xpp_osd_publish_active_record, __ATOMIC_ACQUIRE) &&
           xpp_osd_publish_mode_supported((unsigned int)ui_mode) &&
           __atomic_load_n(&xt4_focal_front_seq, __ATOMIC_ACQUIRE) &&
           xt4_focal_fb_solid[__atomic_load_n(&xt4_focal_front, __ATOMIC_RELAXED)];
}

/* Both screens show a page from the frame buffers, from the programming after its first commit. The painter runs in that
 * same interrupt whenever the page has no buffer yet; a commit in between, on another core, gave it a frame, and it
 * wrote that row by row, out of uncached memory, into stock's surface, which was being scanned: the page came down the
 * screen slowly (camera, 2026-12-26). */
int xpp_osd_publish_scanout_takes(unsigned int width, unsigned int height)
{
    return xpp_osd_publish_xt4_window_ours() && ((width == XT4_LCD_WIDTH && height == XT4_LCD_HEIGHT) ||
                                                 (width == 1280u && height == 960u));
}

unsigned int xpp_osd_publish_xt4_surface(unsigned int width, unsigned int height, unsigned int stride_words)
{
    unsigned int mode = (unsigned int)ui_mode, sequence, front_seq, programmed_ms;
    unsigned int *programmed = width == XT4_LCD_WIDTH ? &xt4_rear_ms : &xt4_viewfinder_ms;
    int prepared;
    /* Both the rear LCD geometry and the viewfinder geometry take the same off-screen 900x600
     * (stride 912) buffer: for the viewfinder the LCDC hardware scaler scales 900x600 -> 1280x960
     * (lib/menu/screen-overlays/xt4-212/frame_tick.c puts that size and scale into the register
     * image together with this address). */
    if (!((width == XT4_LCD_WIDTH && height == XT4_LCD_HEIGHT && stride_words == XT4_LCD_STRIDE) ||
          (width == 1280u && height == 960u && stride_words == 1280u)))
        return 0;
    if (!xpp_osd_publish_mode_supported(mode)) {
        xt4_closing_hold_ticks = 0;
        /* While the window is stock's memory (panorama) stock may write it: a page still open
         * afterwards is painted whole again. */
        if (xt4_focal_front_seq && !xpp_osd_publish_xt4_window_ours())
            xpp_osd_publish_scanout_invalidate();
        xt4_focal_front_seq = 0;
        return 0;
    }
    if (!__atomic_load_n(&xpp_osd_publish_active_record, __ATOMIC_ACQUIRE)) {
        (void)xt4_stamp(&xt4_closed_ms);
        if (xt4_closing_hold_ticks > 0 && xt4_focal_front_seq != 0) {
            --xt4_closing_hold_ticks;
            xt4_scans(xt4_focal_front_seq, xt4_stamp(programmed));
            return XT4_BUFFER_ADDRESS(xt4_focal_front);
        }
        xt4_focal_front_seq = 0;
        return 0;
    }
    programmed_ms = xt4_stamp(programmed);
    xpp_osd_publish_redraw_complete();
    sequence = xpp_osd_publish_published_sequence();
    if (!sequence) {
        if (xpp_osd_publish_try_lock()) {
            if (xpp_osd_publish_published_sequence() == 0) xt4_focal_front_seq = 0;
            xpp_osd_publish_unlock();
        }
        xpp_osd_publish_output_observed(mode);
        if (xpp_osd_publish_is_active() &&
            __atomic_load_n(&xpp_osd_publish_unpublished_redraws, __ATOMIC_RELAXED) <
                XP4_UNPUBLISHED_REDRAW_LIMIT) {
            __atomic_fetch_add(&xpp_osd_publish_unpublished_redraws, 1u, __ATOMIC_RELAXED);
            (void)xpp_osd_publish_request_redraw();
        }
        return 0;
    }
    front_seq = __atomic_load_n(&xt4_focal_front_seq, __ATOMIC_ACQUIRE);
    if (front_seq == sequence) {
        ++xpp_osd_publish_paint_skipped_record;
        xt4_scans(sequence, programmed_ms);
        /* The next frame may start: it is drawn, then waits for the back buffer. */
        if (__atomic_compare_exchange_n(&xt4_report_seq, &front_seq, 0u, 0, __ATOMIC_ACQ_REL,
                                        __ATOMIC_RELAXED)) xpp_osd_publish_output_observed(mode);
        return XT4_BUFFER_ADDRESS(xt4_focal_front);
    }
    if (!xpp_osd_publish_try_lock()) {
        return xt4_focal_front_seq ? XT4_BUFFER_ADDRESS(xt4_focal_front) : 0;
    }
    sequence = xpp_osd_publish_published_sequence();
    prepared = xpp_osd_publish_xt4_prepare_locked(mode, sequence);
    xpp_osd_publish_unlock();
    if (prepared) {
        xt4_scans(sequence, programmed_ms);
        xpp_osd_publish_output_observed(mode);
    }
    return xt4_focal_front_seq ? XT4_BUFFER_ADDRESS(xt4_focal_front) : 0;
}
