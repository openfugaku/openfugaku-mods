#ifndef FM_FOCAL_HOST_PANEL_H
#define FM_FOCAL_HOST_PANEL_H

/* Private: what the X-Processor Pro and 4 touch part (xpp/touch) asks of the
 * body's provider. */

/* The body's current mode can show a Focal page: touches are read only then. */
int FM_FocalHostPanel_mode(void);
/* A stock panel coordinate in Focal screen pixels (both axes, in place). */
void FM_FocalHostPanel_toScreen(unsigned short *x, unsigned short *y);
/* Turns a panel position (panel pixels, in place) as the body's screen is
 * folded. On a body whose screen folds round, the panel turns with the screen
 * and the picture does not; others leave it as it is. */
void FM_FocalHostPanel_unfold(unsigned short *x, unsigned short *y);
/* Capture of the panel starts and stops. */
void FM_FocalHostPanel_opened(void);
void FM_FocalHostPanel_closed(void);
/* The page took a touch report, which stock then never sees: restart stock's
 * power timers as stock does for a touch of its own. */
void FM_FocalHostPanel_touchTaken(void);

#endif
