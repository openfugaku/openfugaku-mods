#ifndef FM_FRAME_PREVIEW_POLICY_H
#define FM_FRAME_PREVIEW_POLICY_H

#include <stdint.h>

/* When a completed-frame preview starts, shows and stops: pure decisions over
 * what the UI tick and the picture load read (host-tested). Every body's
 * implementation fills the view from its own locations. */

enum {
    FM_FramePreview_IDLE,
    FM_FramePreview_RUNNING,
    FM_FramePreview_DRAINING,
    FM_FramePreview_DRAINED,
    FM_FramePreview_FAULT,
};

enum FM_FramePreview_Action {
    FM_FramePreview_NOTHING,
    FM_FramePreview_START,     /* lease memory, start the worker and its helpers */
    FM_FramePreview_DRAIN,     /* stop the threads, release the lease (over several ticks) */
    FM_FramePreview_FINISH,    /* nothing was started and a stop was asked: report DRAINED */
};

/* Movie standby in movie_preview_record_state; recording reads 34. A body
 * without that location reports standby. */
#define FM_FRAME_PREVIEW_RECORD_STANDBY 8u
#define FM_FRAME_PREVIEW_MOVIE_MODE 0x2du

struct FM_FramePreview_View {
    uint32_t status;
    uint32_t stop_requested;  /* a retreat (lifetime hold) or the loader's stop word */
    uint32_t worker_failed;
    uint32_t wanted;          /* the feature wants the preview (False Color: its row) */
    uint32_t record_mode;     /* ui_record_mode */
    uint32_t panel;           /* lcdc_context1 + 0xa4: 0 on the rear LCD */
    uint32_t profile;         /* lcdc_context1 + 0xb4: 2 F-Log2, 3 F-Log2 C */
    uint32_t geometry_ok;     /* FM_FramePreview_geometryFits on the source's size and pitch */
    uint32_t live_picture;    /* the image's picture is one of the live buffers */
    uint32_t menu_open;       /* the shooting screen is not up (a menu, or another UI mode) */
    uint32_t record_state;    /* movie_preview_record_state */
};

/* F-Log2 Movie on the rear LCD with a picture shape the frames hold. */
int FM_FramePreview_profile(const struct FM_FramePreview_View *view);
/* The picture load may hand the LCD a finished frame. */
int FM_FramePreview_show(const struct FM_FramePreview_View *view);
/* The rear LCD's picture load: what it hands the LCD for the stock address
 * `stock` (`stock_live`: one of the live buffers), with `frame` the newest
 * finished private frame (0 none). `counted` is set when the load holds the
 * selector gate; one that finds the gate taken by the worker or the drain
 * keeps the private frame the LCD got last while the preview still shows,
 * instead of flashing one stock picture. That frame is still valid: a retired
 * frame is written again, and the lease released, only three counted loads
 * later, and an uncounted load counts nothing. *shown is that frame, 0 after
 * a stock picture; the body clears it wherever it forgets its frames. */
uint32_t FM_FramePreview_picture(const struct FM_FramePreview_View *view, uint32_t stock,
                                 int stock_live, uint32_t frame, int counted, uint32_t *shown);
/* What the UI tick does now. */
enum FM_FramePreview_Action FM_FramePreview_tickAction(const struct FM_FramePreview_View *view);
/* The status a finished drain leaves: DRAINED after a retreat (terminal),
 * IDLE after the feature let go or F-Log2 Movie was left (it may start
 * again). */
uint32_t FM_FramePreview_afterDrain(const struct FM_FramePreview_View *view);
/* The source's picture shape fits a frame of `capacity` bytes and the
 * 16-byte alignment FM_FramePreviewRender is promised. */
int FM_FramePreview_geometryFits(uint32_t size_word, uint32_t pitch, uint32_t capacity);

#endif
