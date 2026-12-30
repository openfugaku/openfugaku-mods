#ifndef XPP_GL_H
#define XPP_GL_H

#include "xpp_osd_publish.h"
#include "fm_gl_display.h"
#include "fm_event.h"

/* The stock display output's panel: the rear LCD and the EVF run the same
 * controller output with different timing (window.c). */
enum { FM_XPP_PANEL_LCD = 0, FM_XPP_PANEL_EVF = 1 };
unsigned int FM_xpp_window_panel(void);
/* Whether stock shows a window on this panel that Focal's frame can replace. */
int FM_xpp_window_available(void);

/* Extent of the viewport stock GLES uses for the private color attachment. */
void xpp_gl_render_viewport(unsigned short *width, unsigned short *height);

/* Observe REC/SETUP_REC output passes on the UI task. */
void xpp_gl_set_output_observer(xpp_osd_publish_output_observer observer);

/* Admit a covered scene skip and retain scanout until stock commits again.
 * A caller replacing window 0 can leave its separate live plane visible. */
int FM_XppGL_coverStock(const volatile unsigned char *descriptor, int replaces_window);

/* The caller completed a covered stock scene without submitting it: a GL job
 * waiting for a stock request may retry. */
void FM_XppGL_stockSkipped(void);

/* A different renderer returned graphics memory. Retry a waiting lease. */
void FM_XppGL_graphicsAvailable(void);
int FM_XppGL_waitingForGraphics(void);
/* Graphics memory was returned: a page waiting for an artwork picture can draw again. */
FM_NOTICE_EVENT(FM_XppGraphicsAvailable, FM_EVENT_TASK, "graphics pool owner", FM_EVENT_MAY_SCHEDULE, 0);

/* A stock screen handed the panel back to Focal. */
void FM_XppGL_stockHandoffReturned(void);
/* While on, hiding the page over an open stock menu keeps its last frame up
 * and requests no stock redraw: stock is still changing to the screen the
 * page hides for. Its first undiscarded pass takes the window. */
void FM_XppGL_awaitStockScene(int on);

/* A stock scene was completed without a pass for a page that will not cover
 * it: ask stock for one pass of the screen it shows now. Task context. */
void FM_XppGL_stockSceneRedraw(void);

/* A Focal frame is scanning out in the LCD window: what the panel shows. */
int FM_XppGL_onScreen(void);

/* Stop presenting and request retirement. Only the UI task waits or releases. */
void FM_XppGL_retireScanout(unsigned int next_mode);
void FM_XppGL_preparePlayback(void);
void FM_XppGL_cancelPlayback(void);
void FM_XppGL_stockPlaybackOutput(unsigned int base);
/* Stock names a new screen before it draws it, so its output holds the last screen for a while.
 * FM_XppGL_stockPlayPasses: how many OSD passes in a row began and ended on `screen` in PLAY, also
 * while a page covers them. With one, the output holds that screen. */
void FM_XppGL_stockPlayPass(void);
unsigned int FM_XppGL_stockPlayPasses(unsigned int screen);
void FM_XppGL_requestStockPlayPass(void);

/* A page provider owns the PLAY screen: PLAY becomes a mode in which a page
 * may take the scanout lease and stock's OSD window, as in REC. The lease is
 * retired at every change into or out of PLAY. Called once at start by the
 * provider; without it PLAY never holds a lease. */
void FM_XppGL_playbackPage(unsigned int enabled);

/* Hide stock's PLAY entry behind the one-pixel OSD window from PLAY entry
 * until the page's own first frame is up. The provider arms it at PLAY entry
 * and drops it when its first frame has been shown; the commit that programs
 * the page's requested frame also ends it, unless it was armed with 2 (held).
 * No clear runs per pass. Never
 * armed outside PLAY; a mode change out of PLAY drops it. */
void FM_XppGL_playbackEntryCover(int enabled);
int FM_XppGL_playbackEntryCovered(void);

/* Native probes can read these records without calling firmware code. */
extern struct FM_GLStats xpp_gl_stats_record;
extern volatile enum FM_GLDisplayState xpp_gl_state_record;
extern volatile unsigned int xpp_gl_ack_count_record;
extern volatile unsigned int xpp_gl_ack_sequence_record;
extern volatile unsigned int xpp_gl_open_count_record;
extern volatile unsigned int xpp_gl_show_count_record;
extern volatile unsigned int xpp_gl_hide_count_record;
extern volatile unsigned int xpp_gl_close_count_record;
extern volatile unsigned int xpp_gl_lease_failures_record;
extern volatile unsigned int xpp_gl_lease_reason_record;

/* Frames drawn again because the graphics pool ran out of memory in them. */
extern volatile unsigned int xpp_gl_memory_retries_record;
/* Closes that met a graphics error; the display closes all the same. */
extern volatile unsigned int xpp_gl_close_errors_record;

/* The picture a shown page could not draw yet, 1 for a whole frame, 0 for
 * none: the graphics pool had no room for it. Who holds spare pool memory can return some
 * and ask the page to draw again. */
extern volatile unsigned int xpp_gl_artwork_wait_record;

/* The kernel tick, never 0, from which a page is due that opens after stock
 * has left REC (it may lie ahead); 0 for none. Who holds spare pool memory
 * while REC runs returns it once that tick has come, checking on its own
 * frames: they prove a buffer free and end with REC. */
extern volatile unsigned int xpp_gl_page_due_record;

/* Freeze diagnosis (focalized-ui's flight recorder): counts of the interrupt
 * paths, each written by one path only, and a snapshot of the window state.
 * Reading them changes nothing. */
struct FM_XppWindowFlight {
    unsigned int commits, commit_owed, boundaries, boundary_owed, notifies;
    unsigned int arms, arm_failures, hides, retires, stock_displays;
};
extern volatile struct FM_XppWindowFlight FM_xpp_window_flight;
enum {
    FM_XPP_FLIGHT_VISIBLE = 1u << 0,
    FM_XPP_FLIGHT_RETIRING = 1u << 1,
    FM_XPP_FLIGHT_REQUESTED = 1u << 2,
    FM_XPP_FLIGHT_PROGRAMMED = 1u << 3,
    FM_XPP_FLIGHT_FRONT = 1u << 4,
    FM_XPP_FLIGHT_LOCKED = 1u << 5,
    FM_XPP_FLIGHT_WAIT_BOUNDARY = 1u << 6,
    FM_XPP_FLIGHT_ARMED = 1u << 7,
    FM_XPP_FLIGHT_OWED = 1u << 8,
    FM_XPP_FLIGHT_STOCK_AT_SKIP = 1u << 9,
    FM_XPP_FLIGHT_OWNED = 1u << 10,
    FM_XPP_FLIGHT_STOCK_DISPLAY = 1u << 11,
};
unsigned int FM_xpp_window_flight_state(void);

/* Stock owns the display: the page handed the panel to a stock screen for a
 * while (the playback handoff). In that state stock's own OSD passes present
 * exactly as without the library: no window programming, no cover, no stale
 * page frame over stock's scene, and no page frames accepted. UI task sets it
 * before the page hides and clears it once the page owns the panel again. */
void FM_XppGL_stockDisplay(unsigned int on);
/* While stock owns the display, keep one PLAY screen of stock's off the panel from its first
 * commit, before the UI task can see that stock opened it. With `word`, only while *word is
 * `value`. Screen 0 ends it, and so does each FM_XppGL_stockDisplay call. */
void FM_XppGL_stockWithhold(unsigned int screen, const volatile unsigned int *word, unsigned int value);
int FM_XppGL_playbackExitCover(void);

#endif
