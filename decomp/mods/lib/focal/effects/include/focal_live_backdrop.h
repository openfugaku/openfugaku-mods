#ifndef FOCAL_LIVE_BACKDROP_H
#define FOCAL_LIVE_BACKDROP_H

/* Opt in on the effects compilation, then link a strong provider.
 * Debug builds accept a provider by default; release builds compile the path out
 * unless explicitly enabled. A missing provider leaves rendering unchanged. */
#ifndef FOCAL_FLUID_LIVE_BACKDROP
#ifdef X70MOD_DEBUG
#define FOCAL_FLUID_LIVE_BACKDROP 1
#else
#define FOCAL_FLUID_LIVE_BACKDROP 0
#endif
#endif

#if FOCAL_FLUID_LIVE_BACKDROP
/* x/y/w/h: logical full-image rectangle, top-left origin, clamped to
 * viewport_w/viewport_h (the full logical image, independent of backing offsets).
 * Write tightly packed top-to-bottom RGB565 rows at out_w x out_h.
 * Return positive for a complete sample; zero/negative leaves the UI backdrop
 * unchanged. The renderer borrows no storage after this synchronous call.
 * Nested offscreen targets never call the provider. The batch must have its
 * session allocator installed with Focal_LayerGL_setAllocator. Output resolution
 * preserves the physical crop aspect ratio; quality loss reduces its longest
 * side from 128 to 8 pixels. Upload storage grows per slot and is freed on destroy. */
/* Optional nonzero picture revision. Stable crop/revision reuses the upload;
 * zero disables caching. A revision change during sampling invalidates reuse. */
#ifdef __APPLE__
extern unsigned int Focal_FluidLive_revision(void) __attribute__((weak_import));
extern int Focal_FluidLive_sample(int x, int y, int w, int h,
    int viewport_w, int viewport_h, unsigned short *dest, int out_w, int out_h)
    __attribute__((weak_import));
#else
extern unsigned int Focal_FluidLive_revision(void) __attribute__((weak));
extern int Focal_FluidLive_sample(int x, int y, int w, int h,
    int viewport_w, int viewport_h, unsigned short *dest, int out_w, int out_h)
    __attribute__((weak));
#endif
#endif
#endif
