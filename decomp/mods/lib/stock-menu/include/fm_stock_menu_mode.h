#ifndef FM_STOCK_MENU_MODE_H
#define FM_STOCK_MENU_MODE_H

/* Which of its menus stock's catalog belongs to the camera's mode now: the
 * shooting menu while the camera takes stills, the movie menu while it is
 * set to record movies, on a body that keeps a movie menu of its own. A
 * setting of the other menu is not stock's to offer then (a movie menu's
 * setting changed while the camera takes stills can leave stock waiting
 * for good), so a caller that changes settings reads a row's menu against
 * this first.
 *
 * 1: *root is the menu. 0: the body's catalog does not say. -1: a null
 * argument. UI task. */

#include "fm_stock_menu.h"

int FM_StockMenu_modeRoot(enum FM_StockMenuRoot *root);

#endif
