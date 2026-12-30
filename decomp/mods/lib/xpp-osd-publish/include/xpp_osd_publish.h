#ifndef XPP_OSD_PUBLISH_H
#define XPP_OSD_PUBLISH_H

#define XPP_OSD_PUBLISH_WIDTH 720u
#define XPP_OSD_PUBLISH_HEIGHT 480u
#define XPP_OSD_PUBLISH_PIXEL_BYTES 4u
#define XPP_OSD_PUBLISH_STRIDE (XPP_OSD_PUBLISH_WIDTH * XPP_OSD_PUBLISH_PIXEL_BYTES)
#define XPP_OSD_PUBLISH_FRAME_BYTES (XPP_OSD_PUBLISH_STRIDE * XPP_OSD_PUBLISH_HEIGHT)
#define XPP_OSD_PUBLISH_OUTPUT_UNKNOWN 0xffffffffu

enum xpp_osd_publish_result {
    XPP_OSD_PUBLISH_OK = 0,
    XPP_OSD_PUBLISH_BUSY = -1,
    XPP_OSD_PUBLISH_STATE = -2,
    XPP_OSD_PUBLISH_ARGUMENT = -3,
    XPP_OSD_PUBLISH_MODE = -4,
    XPP_OSD_PUBLISH_NO_STORAGE = -5,
    XPP_OSD_PUBLISH_COALESCED = 1
};

/* Targets with external staging require one XPP_OSD_PUBLISH_FRAME_BYTES
 * buffer. The producer owns its storage and may release it after detaching
 * with NULL. Attach and detach only while publication is inactive. */
int xpp_osd_publish_set_staging(unsigned char *rgba);
enum xpp_osd_publish_format {
    XPP_OSD_STRAIGHT_RGBA,
    XPP_OSD_OPAQUE_BGRA,
};
/* External staging for a smaller window. The producer provides width × height
 * packed pixels. The BGRA option requires fully opaque pixels and a native
 * BGRA destination. Rectangle commits use LCD coordinates within the window. */
int xpp_osd_publish_set_staging_rect(unsigned char *pixels, unsigned int x,
    unsigned int y, unsigned int width, unsigned int height,
    enum xpp_osd_publish_format format);
/* X-E3's single-layer paint call can provide a complete replacement for
 * the stock LCD window. Returns 1 once that stock buffer is ready for its
 * following configure/ack callback. A refusal leaves the buffer untouched. */
int xpp_osd_publish_replace_lcd_paint(unsigned int destination);

/* A successful begin owns the single staging buffer until publish or cancel.
 * Fill the attached window as tightly packed, top-down pixels in its format.
 * Do not retain or write through the pointer after publish/cancel. */
int xpp_osd_publish_begin(unsigned char **rgba);
/* Orders the completed pixels before assigning and publishing a new sequence. */
int xpp_osd_publish_commit(void);
/* XPP publisher. Only pixels inside the supplied rectangle are composed. */
int xpp_osd_publish_commit_rect(unsigned int x, unsigned int y,
    unsigned int width, unsigned int height);
/* X-Processor 4 publisher only. While set, every committed frame is forced fully opaque (alpha
 * 0xff) in the commit's convert pass; deactivating the publisher clears it. */
void xpp_osd_publish_set_opaque_frames(unsigned int opaque);
/* X-Processor 4 publisher only, with opaque frames set: the page from the next frame on is one over
 * the live image. Its stock-order frames keep their alpha, and the display shows the live image
 * where the page draws nothing. The first such frame must be drawn whole: rows left from a solid
 * page may have been made solid on the GL surface too. Deactivating the publisher clears it. */
void xpp_osd_publish_set_live_image(unsigned int shown);
/* Begin a frame the producer writes directly as opaque stock-order words (memory bytes A,B,G,R,
 * alpha 0xff), so the commit has nothing to convert. X-Processor 4 publisher only. MODE when
 * opaque frames are not set: use xpp_osd_publish_begin. Otherwise as begin. */
int xpp_osd_publish_begin_stock_opaque(unsigned int **words);
/* Abandons the current write and invalidates any previous frame. */
int xpp_osd_publish_cancel(void);

/* Ask the stock X-T20 REC OSD path for a redraw. A successful request returns
 * OK even though stock does not expose its queue-send result; an already
 * pending request returns COALESCED; other modes return MODE. The output hook
 * clears the pending request when its next pass arrives. */
int xpp_osd_publish_request_redraw(void);

/* X-Processor 4: a foreground painter that drew over the published frame in this pass says so before it returns.
 * The frame is then painted into this pixmap again on its next pass, not taken as still there. */
void xpp_osd_publish_drawn_over(void);

/* X-Processor 4 publisher only. Whether the memory this body scans frames from is the mods' now.
 * Always 1 but on the X-T4, whose stock uses it in some modes (panorama): a page opens only while it
 * is 1, and closes when it no longer is. */
int xpp_osd_publish_display_memory_free(void);

/* The stock hook composes only while active and in REC or SETUP_REC. */
void xpp_osd_publish_set_active(unsigned int active);
unsigned int xpp_osd_publish_is_active(void);

/* X-T20 task-context retirement after disabling publication. A busy result
 * retains the lease until the producer or compositor drops the frame lock. */
int FM_XppOsd_retire(void);

/* copied_sequence identifies the last completely copied frame; its output key
 * is available in xpp_osd_publish_copied_output_record. A copy alone is not a
 * presentation acknowledgement. */
unsigned int xpp_osd_publish_published_sequence(void);
unsigned int xpp_osd_publish_copied_sequence(void);

/* Read-only telemetry for native probes and diagnostics. Mod callers must use
 * the functions above to change publication state. */
extern volatile unsigned int xpp_osd_publish_active_record;
extern volatile unsigned int xpp_osd_publish_published_record;
extern volatile unsigned int xpp_osd_publish_copied_record;
extern volatile unsigned int xpp_osd_publish_copied_buffer_record;
extern volatile unsigned int xpp_osd_publish_copy_count_record;
/* Stock output calls observed in REC/SETUP_REC (none counted elsewhere). */
extern volatile unsigned int xpp_osd_publish_output_calls_record;
/* Current descriptor-selected hardware output index and the output attached
 * to the latest copied, committed, and acknowledged records. */
extern volatile unsigned int xpp_osd_publish_current_output_record;
extern volatile unsigned int xpp_osd_publish_copied_output_record;
extern volatile unsigned int xpp_osd_publish_committed_output_record;
extern volatile unsigned int xpp_osd_publish_acknowledged_output_record;

/* The last sequence whose display commit was followed by a frame boundary on
 * the current descriptor-selected output. Output changes clear this pending
 * acknowledgement until that output copies and commits a scene. */
unsigned int xpp_osd_publish_acknowledged_sequence(void);
extern volatile unsigned int xpp_osd_publish_acknowledged_record;
extern volatile unsigned int xpp_osd_publish_ack_counts_record[3];

/* Called from the stock output hook after composition. The callback must be
 * bounded and nonblocking; it normally posts work to the UI task. */
typedef void (*xpp_osd_publish_output_observer)(unsigned int mode,
    unsigned int copied_sequence, unsigned int output_calls, unsigned int copy_count);
void xpp_osd_publish_set_output_observer(xpp_osd_publish_output_observer observer);
void xpp_osd_publish_output_observed(unsigned int mode);

#endif
