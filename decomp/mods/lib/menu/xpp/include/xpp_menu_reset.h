/* The engine's part of STILL MENU RESET and SET-UP RESET (target-header switch XPP_MENU_RESET; README "Stock's menu resets"). UI task. */
#ifndef XPP_MENU_RESET_H
#define XPP_MENU_RESET_H

/* Every declared row in a tab of the still menu, also through pages, back to its default by its own set. The rows ask
 * for their saves as after a choice, so the card is written once, when the menu is closed. */
void xpp_menu_still_rows_reset(void);
/* The same for every declared row that asks for it with .set_up_reset, itself or through a page it is on. */
void xpp_menu_set_up_rows_reset(void);
/* Whether stock itself lists the setting `property` in one of those tabs. */
int xpp_menu_still_setting(unsigned int property);

#endif
