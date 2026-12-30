#ifndef FM_SCREEN_OVERLAY_OPACITY_H
#define FM_SCREEN_OVERLAY_OPACITY_H

/* FM_SCREEN_BLENDS_OVERLAYS: 1 where the body can blend what it draws over live view. A feature
 * leaves its controls out of the build where it is 0. */
#include <target/fm_screen_overlay_facts.h>

/* How opaque, in percent, what is drawn over live view is: `menu` for the menus, `indicators` for
 * stock's shooting display. 100 is stock's own. It applies in shooting mode only; a menu without
 * live view behind it and playback stay stock's. One owner; the next frame drawn has the change.
 * Any task. */
void FM_Screen_setOverlayOpacity(unsigned int menu, unsigned int indicators);

/* What was asked for, for whoever draws the layer: 0 to 100. */
unsigned int FM_Screen_menuOpacity(void);
unsigned int FM_Screen_indicatorOpacity(void);

#endif
