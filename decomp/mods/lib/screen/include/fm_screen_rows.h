#ifndef FM_SCREEN_ROWS_H
#define FM_SCREEN_ROWS_H

#include "fm_event.h"
#include "osd_rle.h"

/* FM_SCREEN_PAINTS_ROWS: 1 where FM_ScreenShootingOverlay is published. A feature leaves its
 * painting out of the build where it is 0. */
#include <target/fm_screen_rows_facts.h>

/* A subscription can paint a complete frame, one row at a time. The display
 * task lends the painter its row storage only until the callback returns.
 * Spans must be ordered and disjoint. A zero count leaves the row alone. */
enum { FM_SCREEN_OVERLAY_SPANS = 32 };
typedef unsigned int (*FM_ScreenRow)(void *self, unsigned int y, struct osd_rle_span *spans);
struct FM_ScreenShootingOverlay {
    unsigned int width, height;
    void *surface;
    void (*paint)(void *surface, FM_ScreenRow row, void *self, int under);
};
FM_EVENT(FM_ScreenShootingOverlay, FM_EVENT_TASK, "display conversion", 0, 0);

/* The same frame, published first: for a small sign that has to stay
 * readable the way stock's own marks do. What a subscriber paints here is on
 * the plane before any FM_ScreenShootingOverlay subscriber runs, so a painter
 * there that paints under (bars outside the picture, guide lines) leaves it
 * alone, as it leaves stock's marks alone. Paint under here too: stock's
 * marks win over a sign. */
struct FM_ScreenShootingSigns {
    const struct FM_ScreenShootingOverlay *frame;
};
FM_EVENT(FM_ScreenShootingSigns, FM_EVENT_TASK, "display conversion", 0, 0);

/* 1 while stock shows its shooting display with no menu of its own over it:
 * the state in which FM_ScreenShootingOverlay is published. For a caller that
 * acts on the shooting display without painting, from any task. */
int FM_Screen_shootingShown(void);

#endif
