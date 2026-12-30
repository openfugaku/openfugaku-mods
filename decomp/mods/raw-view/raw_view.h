#ifndef RAW_VIEW_H
#define RAW_VIEW_H

/* Default OFF, and never saved. This value is a display policy, never a
 * native WB/film setting. Changes become visible when live view's parameters
 * are next published; callers own refreshes. */
extern volatile int raw_view_enabled;
/* The mod's name in the menus. */
#if defined(FM_XT20_STOCK_MENU) || defined(XP4_TARGET)
#define RAW_VIEW_NAME "RAW VIEW ASSIST"
#else
#define RAW_VIEW_NAME "RAW VIEW"
#endif
void raw_view_set_enabled(int enabled);
int raw_view_is_enabled(void);

#endif
