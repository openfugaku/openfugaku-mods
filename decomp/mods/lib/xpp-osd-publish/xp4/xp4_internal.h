#ifndef XPP_OSD_PUBLISH_XP4_INTERNAL_H
#define XPP_OSD_PUBLISH_XP4_INTERNAL_H

/* The descriptor-selected frame output (0 or 1) as the stock acknowledgement callbacks pick
 * it, or XPP_OSD_PUBLISH_OUTPUT_UNKNOWN while the stock descriptor pointer is null. */
unsigned int xpp_osd_publish_xp4_output_key(void);
/* Nonzero while an opaque full-screen frame is published and active: every pixel of the pixmap is
 * then written by the painter, so the stock copy into it is skipped. */
unsigned int xpp_osd_publish_xp4_replaces_pixmap(void);
/* In stock's OSD pass, in place of its copy into the pixmap `target`: when an opaque Focal frame
 * replaces the pixmap and `target` is the rear screen's, export the frame with stock's GPU surface
 * copy and record the pixmap as painted; otherwise nothing (the painter paints it). */
void xpp_osd_publish_xp4_gpu_export(unsigned int display, const unsigned int *target);
/* Forget which sequence each stock pixmap holds: stock may have written it. */
void xpp_osd_publish_paint_invalidate(void);
int xpp_osd_publish_mode_supported(unsigned int mode);
/* recheck.c. Whether a recheck of the painted, unreported frame `sequence` is answered without asking stock for
 * another pass, and stock's pass that painted `copied_sequence` ending: what follows it answers none. */
int xpp_osd_publish_recheck_answered(unsigned int sequence);
void xpp_osd_publish_recheck_pass_over(unsigned int copied_sequence);

#define XP4_LCD_DISPLAY 0u
#define XP4_EVF_DISPLAY 1u
#define XP4_BAND_ROWS 8u    /* the detile's tile height; the 480 rows are 60 bands */
/* Redraws requested by the painter while the publisher is active and nothing is published yet,
 * per activation. */
#define XP4_UNPUBLISHED_REDRAW_LIMIT 64u

/* The publisher's state that a body's scanout (below) reads, guarded by the publish lock. */
extern unsigned char *xpp_osd_publish_staging;
extern unsigned int xpp_osd_publish_lazy;
/* Every pixel is made opaque; the page is one over the live image, and the last begun frame was. */
extern unsigned int xpp_osd_publish_force_opaque, xpp_osd_publish_live_image, xpp_osd_publish_live_frame;
extern unsigned int xpp_osd_publish_unpublished_redraws;
extern unsigned int xpp_osd_publish_row[];
extern volatile unsigned int xpp_osd_publish_active_record;
extern volatile unsigned int xpp_osd_publish_copied_record;
extern volatile unsigned int xpp_osd_publish_copied_buffer_record;
extern volatile unsigned int xpp_osd_publish_copy_count_record;
extern volatile unsigned int xpp_osd_publish_paint_rows_record[4];
extern volatile unsigned int xpp_osd_publish_paint_skipped_record;
int xpp_osd_publish_try_lock(void);
void xpp_osd_publish_unlock(void);
void xpp_osd_publish_stamp(unsigned int stage);
/* Whole frames and rows only: a multiple of four words. */
void xpp_osd_publish_copy_words(unsigned int *to, const unsigned int *from, unsigned int count);
/* The published frame stretched over a viewfinder frame of 64/45 its width and 8/5 its height (stretch.c):
 * 1 when it was, 0 for a frame of another size. */
int xpp_osd_publish_stretch_viewfinder(unsigned int lazy, unsigned int *pixels, unsigned int width,
                                       unsigned int height, unsigned int stride);
static inline void xpp_osd_publish_barrier(void)
{
#if defined(__arm__)
    __asm__ volatile("dmb sy" ::: "memory");
#else
    __sync_synchronize(); /* the host tests */
#endif
}

/* The lazy stock-order frame (xpp-gl-session/xt3-511/copy.c): the publish records the tiled
 * texture backing and the painter detiles it, XP4_GL_FRAME_WIDTH words a row. */
void xpp_gl_lazy_backing_clear(void);
/* The next recorded frame keeps its texels' alpha (1) or is fully opaque (0). */
void xpp_gl_lazy_backing_keep_alpha(unsigned int keep);
int xpp_gl_lazy_backing_recorded(void);
void xpp_gl_lazy_backing_row(unsigned int row, unsigned int *line);
void xpp_gl_lazy_backing_row_span(unsigned int row, unsigned int *line, unsigned int x0, unsigned int x1);
/* XP4_BAND_ROWS rows at once, from row XP4_BAND_ROWS * band on. */
void xpp_gl_lazy_backing_band(unsigned int band, unsigned int *lines, unsigned int stride,
                              unsigned int x0, unsigned int x1);

/* Where a published frame is scanned out. A body that scans stock's own display pixmap
 * (scanout_pixmap.c) leaves every call below to the shared painter; a body with its own
 * framebuffer (scanout_xt4_212.c) keeps it current from them. */
/* Output rows [top, bottom) and columns [left, right) of the 720x480 layout changed; clamped. */
void xpp_osd_publish_scanout_note_rows(unsigned int top, unsigned int bottom);
void xpp_osd_publish_scanout_note_columns(unsigned int left, unsigned int right);
/* What the scanout holds is no longer the published frame. */
void xpp_osd_publish_scanout_invalidate(void);
void xpp_osd_publish_scanout_activate(unsigned int active);
/* Whether the memory frames are scanned from is the mods' at the moment; 0 refuses frames as an
 * unsupported mode does. */
int xpp_osd_publish_scanout_available(void);
/* Paint the published frame into the stock pixmap `pixels` of `display` (width x height,
 * `stride` words a row) where the body paints it itself: 1 when it did, 0 for the shared
 * painter. Called with the publish lock held. */
int xpp_osd_publish_scanout_replace(unsigned int display, unsigned int lazy, unsigned int *pixels,
                                    unsigned int width, unsigned int height, unsigned int stride);
/* The painter copied the frame of `mode` for output `key`. */
void xpp_osd_publish_scanout_copied(unsigned int mode, unsigned int key);
/* Only where the target fact XP4_GL_SCANOUT_FRAMES is 1 (the body scans frame buffers of its own): */
/* The frame is drawn and its GL session current, under stock's EGL lock (xpp-gl/xp4/gl.c). */
int xpp_osd_publish_scanout_render(void);
/* The buffer of the next frame is free: xpp_osd_publish_scanout_render would not wait. */
int xpp_osd_publish_scanout_ready(void);
/* 1: the scanout holds the published frame and calls the output observer at the refresh that shows
 * it. 0: only a stock pass will. */
int xpp_osd_publish_scanout_reports_refresh(void);
/* A screen of this size scans the body's own frame buffer: the painter leaves stock's surface alone. */
int xpp_osd_publish_scanout_takes(unsigned int width, unsigned int height);
/* 1, once: a promised report did not come (the display stopped). */
int xpp_osd_publish_scanout_report_overdue(void);
/* The GPU's copy of the drawn frame (xpp-gl-session): solid, or with the alpha it was drawn with. A band
 * is {first row from the top, rows}, both multiples of 8 and at least 32 rows, the least stock gives the
 * copy; no band is the whole frame. */
int xpp_gl_pixmap_copy_frame(unsigned int *pixels, unsigned int keep_alpha,
                             const unsigned int (*bands)[2], unsigned int count);

#endif
