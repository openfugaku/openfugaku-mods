#ifndef FUJIMOD_BUG_REPORT_PAINT_H
#define FUJIMOD_BUG_REPORT_PAINT_H
#include <stdint.h>
#include "fm_osd_surface.h"

/* The report screen is painted into each finished OSD frame from what the
 * image already holds (the font, the wordmark, the build string) and the QR
 * matrix of the link lease, so the screen itself holds no memory. Stock draws
 * the black screen, the white QR ground and the EXIT bar beneath it. */
enum {
    REPORT_SCREEN_WIDTH = 720, REPORT_SCREEN_HEIGHT = 480,
    REPORT_PANEL_WIDTH = 240, REPORT_PANEL_TOP = 24,
    REPORT_TEXT_X = 20, REPORT_TEXT_WIDTH = 220,
    REPORT_QR_X = 240, REPORT_QR_SIDE = 480,
    REPORT_PROGRESS_WIDTH = 320, REPORT_PROGRESS_HEIGHT = 6,
    REPORT_PROGRESS_X = 319, REPORT_PROGRESS_Y = 237
};

/* What one frame shows. `failure` is the line under "report failed" and
 * `qr` the packed matrix (fm_qr_grid.h); either may be null. */
struct report_picture {
    const char *build, *failure;
    const uint8_t *qr;
    unsigned int loading, usb_hint, progress_fill;
};

/* Nonzero when the frame is the one these painters know: 720 x 480. They
 * write nothing on any other. */
int report_paint_knows(const struct FM_OsdSurface *surface);
/* The 720 x 480 the report occupies in a finished frame: its top-left
 * corner, where stock puts the screen's images whatever the frame's size
 * (the X-E2S viewfinder's frame is 1024 x 768). Zero, and `window`
 * unchanged, for a frame smaller than that. */
int report_paint_window(const struct FM_OsdSurface *frame, struct FM_OsdSurface *window);
void report_paint_panel(const struct FM_OsdSurface *surface, const struct report_picture *picture);
void report_paint_progress(const struct FM_OsdSurface *surface, unsigned int fill);
void report_paint_qr(const struct FM_OsdSurface *surface, const uint8_t *qr);
#endif
