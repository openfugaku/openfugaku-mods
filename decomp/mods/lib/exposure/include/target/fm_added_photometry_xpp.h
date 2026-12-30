#ifndef FM_ADDED_PHOTOMETRY_XPP_H
#define FM_ADDED_PHOTOMETRY_XPP_H

/* The added choices' rows in stock's PHOTOMETRY lists (lib/menu-stock-choices/photometry). */
enum { HIGHLIGHT_XPP_MENU_KEY = 5, RAW_HIGHLIGHT_XPP_MENU_KEY = 6 };

extern volatile int highlight_xpp_status;
int highlight_xpp_selected(void);
int highlight_xpp_raw_selected(void);
/* 1 while RAW HIGHLIGHT is offered and IMAGE QUALITY records RAW. */
int raw_highlight_xpp_available(void);
void highlight_xpp_refresh(void);
void highlight_xpp_offer_raw(int offered);
void highlight_xpp_custom_setting_restored(unsigned int operation, unsigned int setting);

/* The exposure input part: raw-input, or no-raw-input where the body's input
 * is not located. */
int raw_highlight_xpp_quality(void);    /* 1 while IMAGE QUALITY records RAW */
void raw_highlight_xpp_changed(void);   /* reapply DYNAMIC RANGE and ISO */

#endif
