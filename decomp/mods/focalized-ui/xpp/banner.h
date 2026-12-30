#ifndef XPP_FOCAL_BANNER_H
#define XPP_FOCAL_BANNER_H

/* Stock's display-in-use toast, drawn by Focal's page (which owns the OSD
 * window the toast would use): the same text, bar geometry and colours on
 * both panels, above every page. */
enum { XPP_FOCAL_BANNER_TEXT_BYTES = 48 };

/* While the page is open: remember the current display state without
 * showing a banner. */
void FM_XppFocal_bannerPrepare(void);
/* The frame step: a display-state change starts the banner; stock's own
 * one-shot timer (XPP_FOCAL_BANNER_MS) ends it, on the clock stock's toast uses. */
void FM_XppFocal_bannerStep(void);
/* The banner layer, after the page layer in the page's component. */
void FM_XppFocal_bannerScreen(void);

/* Probe records (emulator): banners shown and the last text. */
extern volatile unsigned int FM_XppFocal_bannerShows;
extern volatile char FM_XppFocal_bannerText[XPP_FOCAL_BANNER_TEXT_BYTES];

#endif
