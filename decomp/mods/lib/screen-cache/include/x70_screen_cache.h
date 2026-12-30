#ifndef X70_SCREEN_CACHE_H
#define X70_SCREEN_CACHE_H
#include "x70mod.h"
struct FM_OsdSurface;   /* fm_osd_surface.h (lib/osd-surface) */
struct x70_screen_cache_storage {
    unsigned int (*allocate)(unsigned int bytes);
    void (*release)(unsigned int allocation);
};
extern const struct x70_screen_cache_storage x70_screen_cache_object_storage;
extern const struct x70_screen_cache_storage x70_screen_cache_graphics_storage;
/* Caller selects storage and zero-initializes the remaining shared cache.
 * Coordinates
 * are native LCD pixels, like x70_osd_image. Revision identifies content;
 * position changes reuse pixels; dimensions and output changes invalidate. Draw is
 * the existing UILIB painter: native glyphs/images/shapes remain stock-owned.
 * Only appended OSD objects are captured; hardware outlines are unsupported. */
struct x70_screen_cache {
    unsigned int revision, valid, width, height, capacity[2], allocation[2], front;
    int x, y;
    unsigned int count, ready, renders;
    int error;
    int raster_x, raster_y;
    struct { void *object; unsigned int kind, group; } objects[128];
    const struct x70_screen_cache_storage *storage;
    /* Under COPY, enable stock's OSD window for this cache even when stock
     * drew nothing: set for a screen the overlay owns, not for decorations. */
    unsigned int shows_screen;
};
enum x70_screen_cache_mode { X70_SCREEN_CACHE_COMPOSITOR, X70_SCREEN_CACHE_COPY, X70_SCREEN_CACHE_OFF };
extern volatile unsigned int x70_screen_cache_mode;
int x70_screen_cache_set_mode(enum x70_screen_cache_mode mode);
void x70_screen_cache_present(struct x70_screen_cache *cache, unsigned int revision,
    int x, int y, unsigned int width, unsigned int height, void (*draw)(void));
/* A painter keeps no pixels: it writes its picture into each finished stock
 * OSD frame, on the graphics task, at the point where COPY blends a cache,
 * so it borrows nothing and cannot be refused. Call from the UILIB overlay
 * callback on every pass that should show it, like a presentation; the pass
 * that leaves it out withdraws it. It paints in every OVERLAY RENDERING mode
 * and the frame it painted is always shown. The painter must be bounded and
 * may not wait, allocate or call stock; it writes only through the
 * FM_OsdSurface functions, which clip to the frame. Two painters a pass. */
typedef void (*x70_screen_painter)(const struct FM_OsdSurface *surface);
void x70_screen_cache_paint(x70_screen_painter painter);
/* On the graphics task (a frame-complete observer): whether the frame just
 * completed was painted by `painter`. Zero after the pass that left it out
 * has been presented, when whatever the painter reads may be given back. */
int x70_screen_cache_painter_shown(x70_screen_painter painter);
/* The menu renderer brackets one complete passive + foreground pass. */
void x70_screen_cache_begin(void);
void x70_screen_cache_end(void);
/* Withdraw the cache and stop its painter first. Returns -16 while an output
 * or exclusive session still references its pixels. Call after a completed
 * stock frame; releases both bitmap banks and temporary native handles. */
int x70_screen_cache_release(struct x70_screen_cache *cache);
/* The ready caches of the latest complete menu pass, for a display that
 * draws them itself instead of stock's OSD (a Focal-drawn shooting screen).
 * Pixels are straight-alpha 32-bit A,B,G,R words, width per row; revision
 * changes whenever the pixels do. Returns how many were written. */
struct x70_screen_cache_bitmap {
    const unsigned int *pixels;
    int x, y;
    unsigned int width, height, revision;
};
unsigned int x70_screen_cache_published(struct x70_screen_cache_bitmap *bitmaps, unsigned int max);
#endif
