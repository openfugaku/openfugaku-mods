/* lib/osd-image on the X-Processor 4 (X-T3): drawing into the frame buffer the stock vglib
 * publishes to the LCD controller. There is no object pool: the owner of a frame (the hook on the
 * stock present function) brackets its painters with x70_osd_frame_begin/end, and painters
 * blend straight-alpha ARGB into the frame. Integer arithmetic only.
 *
 * A frame pixel is four memory bytes alpha, blue, green, red: the stock OSD pixel order, a
 * little-endian word with alpha in bits 0..7 and red in bits 24..31. An X-T3 5.11 shows ARGB
 * 0xff2080e0 stored as a plain word as pink, and 0xff000000 not at all (camera runs 2026-11-11 and
 * 2026-11-12). The frame holds vglib's premultiplied pixels. */
#ifndef X70_OSD_FRAME_H
#define X70_OSD_FRAME_H

/* The stock display frames (lib/menu/screen-overlays/xp4, lib/stock-display/xp4/framing): the rear screen pixmap
 * and the viewfinder frame with its live view rows between the information bars. The defaults are
 * the X-T3 5.11's; a target header (decomp/mods/targets/TARGET.h) names another body's (X-Pro3
 * 2.00: rear screen 900 x 600). A pixmap row is the width rounded up to 16 pixels. */
#ifndef XPP_OVERLAY_LCD_WIDTH
#define XPP_OVERLAY_LCD_WIDTH 720
#define XPP_OVERLAY_LCD_HEIGHT 480
#endif
#ifndef XPP_OVERLAY_EVF_WIDTH
#define XPP_OVERLAY_EVF_WIDTH 1280
#define XPP_OVERLAY_EVF_HEIGHT 960
#define XPP_OVERLAY_EVF_LIVE_TOP 54
#define XPP_OVERLAY_EVF_LIVE_HEIGHT 852
#endif
#define XPP_OVERLAY_ROW_PIXELS(width) (((width) + 15u) & ~15u)

/* The straight-alpha ARGB source over the premultiplied frame pixel destination; returns a
 * premultiplied frame pixel. */
unsigned int x70_osd_blend(unsigned int destination, unsigned int source);

/* Makes pixels (width x height, row stride width) the current frame, with a layout of the same
 * size. */
void x70_osd_frame_begin(void *pixels, unsigned int width, unsigned int height, unsigned int display);
/* Inside a frame: the stock screen in it is a width x height layout stretched over the whole frame.
 * Positions and sizes given to the drawing functions below are then layout coordinates, and
 * images are stretched with it (nearest neighbor). The frame size stays the frame's. */
void x70_osd_frame_layout(unsigned int width, unsigned int height);
/* Inside a frame: rows start stride pixels apart (at least the frame width), for a surface whose
 * rows are padded beyond the visible width (X-T4 rear screen: 900 visible, 912 per row). Ignored
 * in a window. */
void x70_osd_frame_stride(unsigned int stride);
/* Inside a frame, before x70_osd_frame_layout: only the width x height rectangle at (left, top)
 * of the frame has pixels, in pixels (rows width apart), for a frame that is not a whole surface
 * (X-T4 live view: the identity drawn for an LCD controller's own picture layer). The frame keeps
 * its size and positions stay frame or layout coordinates, so painters place themselves as on the
 * whole frame; drawing is clipped to the window and lands in pixels, and the dirty rectangle is in
 * frame coordinates. Ignored unless the rectangle lies inside the frame. */
void x70_osd_frame_window(void *pixels, int left, int top, unsigned int width, unsigned int height);
/* Inside a frame: the rows [*top, *bottom) the drawing functions have changed so far (empty when
 * *top >= *bottom), so a caller can write back only those to memory a display reads. */
void x70_osd_frame_dirty_rows(int *top, int *bottom);
/* Inside a frame: the rectangle the drawing functions have changed so far, columns [*left, *right)
 * of rows [*top, *bottom) (empty when *top >= *bottom). */
void x70_osd_frame_dirty_rect(int *left, int *top, int *right, int *bottom);
/* Inside a frame: 1 when a drawing function has changed some pixel of this row (rows 0..1023). */
int x70_osd_frame_row_dirty(int row);
void x70_osd_frame_end(void);
/* 1 inside a frame; display index and size of the current frame (0 outside one). */
int x70_osd_frame_active(void);
void *x70_osd_frame_pixels(void);
unsigned int x70_osd_frame_display(void);
unsigned int x70_osd_frame_width(void);
unsigned int x70_osd_frame_height(void);
unsigned int x70_osd_frame_stride_pixels(void);
/* Logical dimensions set by x70_osd_frame_layout, otherwise the frame's
 * dimensions. Both are zero outside a frame. */
unsigned int x70_osd_frame_layout_width(void);
unsigned int x70_osd_frame_layout_height(void);

/* Blends argb over the rectangle, clipped to the frame. Returns the pixels blended
 * (0 outside a frame or when nothing is visible). */
unsigned int x70_osd_fill_rect(int x, int y, int width, int height, unsigned int argb);
/* The same rectangle drawn under the frame's pixels: each premultiplied frame pixel is
 * composed over the straight-alpha argb, so stock drawing already in the frame stays in front
 * unchanged where it is opaque. A pixel that already holds what argb leaves on a transparent one is
 * not blended again, so repeating a fill, or crossing another of the same color, changes nothing there. */
unsigned int x70_osd_fill_rect_under(int x, int y, int width, int height, unsigned int argb);

/* Blends the width x height ARGB image (row stride width) with its top-left corner at (x, y),
 * clipped to the frame. Returns the pixels blended (0 outside a frame or when nothing is visible). */
unsigned int x70_osd_blit(int x, int y, const unsigned int *pixels, unsigned int width, unsigned int height);

/* x70_osd_blit for an image in the stock OSD pixel order (bytes A,B,G,R: alpha in the low byte). */
unsigned int x70_osd_blit_stock_order(int x, int y, const unsigned int *pixels, unsigned int width, unsigned int height);

#endif
