/* Passive screen overlays, drawn after stock and menu content on every OSD
 * render (menus, tab rail, popups and live view). Register during early init.
 * Draw callbacks may queue OSD objects; they must not mutate UI state or post
 * redraws. Returns 0 (also for a callback already registered), -22 for a null
 * callback or -28 when the registry is full. Every refusal is recorded in
 * x70_screen_overlay_refusals (count) and x70_screen_overlay_refused_draw /
 * _refused_error (latest), so a dropped overlay is visible whether or not the
 * caller checks the result.
 *
 * Capacity: the card build registers 5 (lib/bindings indicator, FUJIMOD build
 * footer, SNAP FOCUS, DISPOSABLE, ZONE FOCUS); every registrant in the tree
 * (also EYE FOCUS and the Focalized UI session) is 7. Four dropped ZONE FOCUS
 * silently. */
#ifndef X70_SCREEN_OVERLAY_H
#define X70_SCREEN_OVERLAY_H
#define X70_SCREEN_OVERLAYS 16
/* Independent foreground painters: bug reports, the power-on wordmark and
 * any later full-screen owner. */
#define X70_FOREGROUND_OVERLAYS 4
extern unsigned int x70_screen_overlay_refusals;
extern void (*x70_screen_overlay_refused_draw)(void);
extern int x70_screen_overlay_refused_error;
/* SDK groups paint in descending order: group 0 is in front. */
#define X70_SCREEN_FOREGROUND_GROUP 0
int x70_screen_overlay_register_feature(void (*draw)(void), unsigned int feature);
/* X-Processor 4 bodies (lib/menu/screen-overlays/xp4) only. A painter that needs the whole frame in live view (crop bands, a ghost image, framing guides) registers a
 * callback that returns nonzero while it will draw. On the X-T4 2.12 live-view painters otherwise draw only into
 * a small label shown on the controller's own picture layer (xt4-212/frame_tick.c, a drawing outside it is
 * clipped); while any such callback returns nonzero they draw into stock's OSD surface instead, where the whole
 * frame is available (the identity then flickers in the viewfinder in some performance modes, so return 0
 * whenever the painter has nothing to draw). On the X-T4 the callback runs on every controller programming, inside
 * the nested display interrupt callback (core 3, system mode): it reads state only, never blocks, and must be cheap. Returns 0, -22 for a null callback, -28 when the four
 * slots are taken. On other bodies the painters already draw into the whole surface: returns 0, does nothing. */
int x70_screen_overlay_register_full_frame(int (*wanted)(void));
/* X-Processor 4 bodies only. Shows the X-T4 2.12 live-view label (above) opaque instead of see-through, so its
 * white text is pure white on screen; call it once during early init. Other bodies have no label: does nothing. */
void FM_ScreenOverlay_opaqueLabel(void);
/* Queue bounded work on UILIB after its current event; no OSD redraw. The
 * callback owns its stack needs and must preserve shared font configuration. */
int x70_screen_overlay_post(void (*callback)(void));
/* Foreground painters. Each owns its visibility through a read-only
 * callback; while one is visible, the passive overlays and stock shooting
 * information are hidden, including hardware focus outlines. Visible
 * painters draw in registration order. Returns 0 (also for a draw callback
 * already registered), -22 for a null callback or -28 when the foreground
 * registry is full (recorded as a refusal like x70_screen_overlay_register).
 * Native canvas text/help are available inside a painter. Objects are
 * submitted in foreground order. */
int x70_screen_overlay_register_foreground_feature(void (*draw)(void), int (*visible)(void),
                                                  unsigned int feature);
/* Read-only visibility of any registered foreground painter. */
int FM_ScreenOverlay_foregroundVisible(void);
/* The registering mod's feature (lib/features): a hidden feature's overlay
 * and painter are neither drawn nor visible. */
int x70_screen_overlay_register(void (*draw)(void));
int x70_screen_overlay_register_foreground(void (*draw)(void),int (*visible)(void));
#ifdef FM_FEATURE_KEY
#define x70_screen_overlay_register(draw) x70_screen_overlay_register_feature((draw), FM_FEATURE_KEY)
#define x70_screen_overlay_register_foreground(draw, visible) \
    x70_screen_overlay_register_foreground_feature((draw), (visible), FM_FEATURE_KEY)
#endif
int fm_feature_hidden(unsigned int key) __attribute__((weak));
static inline int x70_screen_overlay_hidden(unsigned int feature)
{ return feature && fm_feature_hidden && fm_feature_hidden(feature); }
#endif
