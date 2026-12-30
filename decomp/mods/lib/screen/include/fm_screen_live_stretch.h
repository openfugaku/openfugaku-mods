#ifndef FM_SCREEN_LIVE_STRETCH_H
#define FM_SCREEN_LIVE_STRETCH_H

/* FM_SCREEN_STRETCHES_LIVE: 1 where the body can show stock's live view at another shape. A
 * feature leaves its controls out of the build where it is 0. */
#include <target/fm_screen_live_facts.h>

/* The horizontal stretch stock's live view is shown with, in hundredths (133 for an adapter
 * that squeezes 1.33x); 100 for stock's own picture. The whole picture stays visible: the
 * corrected shape is fitted and centered in the rectangle stock shows it in. */
typedef unsigned int (*FM_ScreenLiveStretchQuery)(void);

/* One owner. The body asks each time stock sets up its live view, so a change shows at the
 * next update. */
void FM_Screen_setLiveStretch(FM_ScreenLiveStretchQuery query);

#endif
