/* lib/screen-cache on the X-Processor Pro (X-T20 2.11) and the X-Processor 4 (X-T3): the
 * x70_screen_cache API without retained pixels (README.md, "X-Processor Pro" and "X-Processor 4").
 *
 * The X70 library captures a painter's OSD objects once, rasterizes them through VGLIB and
 * blends or presents the cached pixels on later frames. The X-T20 has no counterpart of that
 * readback path (egl_copy_surface_to_pixmap) or of the hardware window model the COMPOSITOR mode
 * uses. Here a presentation runs the painter on every overlay pass: its objects go into the stock
 * object lists like any stock object, and stock draws them into the OSD buffer it redraws in full
 * each frame. COMPOSITOR therefore draws as COPY does; OFF draws nothing. The cache records the
 * last geometry and revision so consumers can read it as on the X70, and release never refuses,
 * because no output holds cached pixels. */
#include "x70mod.h"
#include "x70_screen_cache.h"

X70_SHARED volatile unsigned int x70_screen_cache_mode = X70_SCREEN_CACHE_COPY;

/* No pixels are retained, so neither storage is ever allocated from; both stay valid
 * selections for consumers written for the X70. */
static unsigned int allocate(unsigned int size) { (void)size; return 0; }
static void release(unsigned int allocation) { (void)allocation; }
const struct x70_screen_cache_storage x70_screen_cache_object_storage = { allocate, release };
const struct x70_screen_cache_storage x70_screen_cache_graphics_storage = { allocate, release };

void x70_screen_cache_begin(void) {}
void x70_screen_cache_end(void) {}

void x70_screen_cache_present(struct x70_screen_cache *cache, unsigned int revision,
    int x, int y, unsigned int width, unsigned int height, void (*draw)(void))
{
    if (!cache || !draw) return;
    if (!cache->storage) { cache->error = -22; return; }
    if (x70_screen_cache_mode == X70_SCREEN_CACHE_OFF) return;
    if (!width || !height || x < 0 || y < 0) return;
    cache->revision = revision;
    cache->x = cache->raster_x = x;
    cache->y = cache->raster_y = y;
    cache->width = width;
    cache->height = height;
    cache->valid = 1;
    cache->ready = 1;
    cache->error = 0;
    ++cache->renders;
    draw();
}

int x70_screen_cache_release(struct x70_screen_cache *cache)
{
    if (!cache || !cache->storage) return -22;
    cache->valid = 0;
    cache->ready = 0;
    cache->error = 0;
    return 0;
}

/* Stock draws every painter's objects itself: no retained bitmaps. */
unsigned int x70_screen_cache_published(struct x70_screen_cache_bitmap *bitmaps, unsigned int max)
{
    (void)bitmaps;
    (void)max;
    return 0;
}
