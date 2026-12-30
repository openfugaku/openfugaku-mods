#ifndef FM_XPP_GL_WINDOW_H
#define FM_XPP_GL_WINDOW_H

typedef void (*FM_XppWindowBoundary)(unsigned int address);

/* Interpose the checked stock OSD field writes during event 2. */
unsigned int FM_xpp_window_stock_word(unsigned int offset, unsigned int value);

/* The caller owns both DMA-capable scanout buffers until quiet. */
int FM_xpp_window_available(void);

/* Why the LCD window cannot take a Focal frame now (0: it can). The register
 * copies let native probes see the controller state without reading it. */
enum {
    FM_XPP_WINDOW_RETIRING = 1u << 0,
    FM_XPP_WINDOW_MODE = 1u << 1,
    FM_XPP_WINDOW_EXTENT = 1u << 2,
    FM_XPP_WINDOW_OSD_OFF = 1u << 3,
    FM_XPP_WINDOW_FORMAT = 1u << 4,
    FM_XPP_WINDOW_NO_STOCK = 1u << 5,
    FM_XPP_WINDOW_FOREIGN = 1u << 6, /* unused since the page took window 0 */
};
struct FM_XppWindowRegisters {
    unsigned int flags, extent, control, format, base, front;
};
unsigned int FM_xpp_window_unavailable_reason(struct FM_XppWindowRegisters *seen);
unsigned int FM_xpp_window_panel(void);
/* 1 while a view-mode switch has stock's window bits off and the page's
 * request is kept (no program, no cover). */
int FM_xpp_window_settling(void);
int FM_xpp_window_mode_allows_lease(unsigned int mode);
int FM_xpp_window_export_ready(void);
void FM_xpp_window_set_boundary(FM_XppWindowBoundary boundary);
/* Set to zero to compare against task-side pixel scaling on X-T20. */
#ifndef XPP_GL_HARDWARE_MENU_OPACITY
#define XPP_GL_HARDWARE_MENU_OPACITY 1
#endif

int FM_xpp_window_queue(unsigned int address, int opaque, unsigned int panel,
                        unsigned int percent);
void FM_xpp_window_hide(void);
/* Stock owns the display: the page handed the panel to a stock screen (the
 * playback handoff). While set, window 0 is stock's alone: stock's commits run
 * untouched, nothing of the page is programmed or put over stock's scene, and
 * the page's queued frames are refused. The UI task sets it before it hides the
 * page and clears it once the page takes the panel again. */
void FM_xpp_window_stockDisplay(unsigned int on);
int FM_xpp_window_stockDisplayActive(void);
void FM_xpp_window_begin_native_request(void);
void FM_xpp_window_play_pass_begins(void);
void FM_xpp_window_stop_exports(void);
void FM_xpp_window_playback_departure(void);
unsigned int FM_XppGL_scanoutBlank(void);
void FM_xpp_window_playback_return(void);
int FM_xpp_window_playback_pending(void);
/* A page provider's PLAY entry cover: the window keeps the one-pixel blank
 * until the page's own first frame is up (1), or whenever the page has no frame
 * until the provider drops it (2). Never armed outside PLAY. */
void FM_XppGL_playbackEntryCover(int enabled);
int FM_XppGL_playbackEntryCovered(void);
int FM_xpp_window_retiring(void);
void FM_xpp_window_retire(void);
int FM_xpp_window_request_native(int again);
void FM_xpp_window_released(void);
unsigned int FM_xpp_window_front(void);
int FM_xpp_window_quiet(void);

/* Overlay opacity (lib/screen): the Focal page is scaled only in REC, stock's
 * own OSD plane only in REC outside a menu and while no Focal page is on
 * screen; SET-UP and playback stay stock-opaque. */
unsigned int FM_xpp_page_percent(void);
/* Scale the alpha byte of `words` straight A,B,G,R pixels at `address`. */
void FM_xpp_alpha_scale(unsigned int address, unsigned int words, unsigned int percent);

#endif
